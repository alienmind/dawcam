#include "AudioCapture.h"

namespace
{
    constexpr int writerPollMs = 5;

    juce::uint64 pack(juce::uint32 seq, int takeId) noexcept
    {
        return ((juce::uint64) seq << 32) | (juce::uint32) takeId;
    }
}

AudioCapture::AudioCapture()
    : juce::Thread("LiveCam audio writer")
{
    startThread();
}

AudioCapture::~AudioCapture()
{
    stopThread(4000);
    drain();
    closeAllTakes("plugin closed");
}

void AudioCapture::allocate(double rate, int channels)
{
    const auto capacity = juce::jmax(8192, (int) std::ceil(rate * fifoSeconds));
    fifoBuffer.setSize(channels, capacity, false, true, false);
    fifo = std::make_unique<juce::AbstractFifo>(capacity);
    silence.setSize(channels, 4096);
    silence.clear();
}

void AudioCapture::prepare(double newRate, int newChannels)
{
    newChannels = juce::jmax(1, newChannels);

    if (fifo != nullptr && newRate == sampleRate.load() && newChannels == numChannels.load())
        return;

    // processBlock is not running here, so both sides of the FIFOs can be reset once the
    // writer thread is stopped.
    stopThread(4000);
    drain();
    closeCurrent("audio format changed");

    allocate(newRate, newChannels);
    eventFifo.reset();
    appliedTake = 0;
    writePosition = 0;
    readPosition = 0;
    pendingGap = 0;

    sampleRate.store(newRate);
    numChannels.store(newChannels);
    ++formatEpoch;

    startThread();
}

void AudioCapture::registerTake(std::shared_ptr<AudioTake> take)
{
    const juce::ScopedLock sl(takesLock);
    takes[take->id] = std::move(take);
}

juce::uint32 AudioCapture::requestTake(int takeId) noexcept
{
    const auto seq = (juce::uint32) (request.load() >> 32) + 1;
    request.store(pack(seq, takeId));
    return seq;
}

bool AudioCapture::hasAudioThreadSeen(juce::uint32 requestSeq) const noexcept
{
    // Sequence numbers only grow, and 2^32 requests will not happen in one session.
    return ackSeq.load() >= requestSeq;
}

void AudioCapture::forceClose(int takeId)
{
    const juce::ScopedLock sl(takesLock);
    forceCloseRequests[takeId] = true;
}

//==============================================================================
void AudioCapture::push(const float* const* channels, int numInputChannels, int numSamples,
                        juce::int64 hostSample) noexcept
{
    if (fifo == nullptr || numSamples <= 0)
        return;

    const auto word = request.load();
    const auto seq = (juce::uint32) (word >> 32);
    const auto wanted = (int) (word & 0xffffffffu);

    if (wanted != appliedTake && eventFifo.getFreeSpace() > 0)
    {
        const auto scope = eventFifo.write(1);
        auto& e = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        e.type = Event::switchTake;
        e.position = writePosition;
        e.takeId = wanted;
        e.ticks = juce::Time::getHighResolutionTicks();
        e.hostSample = hostSample;
        e.gapSamples = 0;
        appliedTake = wanted;
        pendingGap = 0;
    }

    if (appliedTake != 0)
    {
        if (pendingGap > 0 && eventFifo.getFreeSpace() > 0)
        {
            const auto scope = eventFifo.write(1);
            auto& e = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
            e.type = Event::gap;
            e.position = writePosition;
            e.takeId = appliedTake;
            e.ticks = 0;
            e.hostSample = -1;
            e.gapSamples = (int) juce::jmin<juce::int64>(pendingGap, std::numeric_limits<int>::max());
            pendingGap = 0;
        }

        if (fifo->getFreeSpace() >= numSamples)
        {
            const auto scope = fifo->write(numSamples);
            const auto chans = fifoBuffer.getNumChannels();

            for (int ch = 0; ch < chans; ++ch)
            {
                const float* src = ch < numInputChannels ? channels[ch] : nullptr;

                if (scope.blockSize1 > 0)
                {
                    if (src != nullptr) fifoBuffer.copyFrom(ch, scope.startIndex1, src, scope.blockSize1);
                    else                fifoBuffer.clear(ch, scope.startIndex1, scope.blockSize1);
                }

                if (scope.blockSize2 > 0)
                {
                    if (src != nullptr) fifoBuffer.copyFrom(ch, scope.startIndex2, src + scope.blockSize1, scope.blockSize2);
                    else                fifoBuffer.clear(ch, scope.startIndex2, scope.blockSize2);
                }
            }

            writePosition += numSamples;
        }
        else
        {
            pendingGap += numSamples;
            droppedSamples.fetch_add(numSamples);
        }
    }

    ackSeq.store(seq);
}

//==============================================================================
void AudioCapture::run()
{
    while (! threadShouldExit())
    {
        // Read the close requests before draining, so a start event pushed before the request
        // was made is always applied first.
        std::map<int, bool> toClose;
        {
            const juce::ScopedLock sl(takesLock);
            toClose.swap(forceCloseRequests);
        }

        drain();

        for (const auto& [id, unused] : toClose)
        {
            juce::ignoreUnused(unused);

            if (current != nullptr && current->id == id)
            {
                closeCurrent("audio stopped arriving");
                continue;
            }

            std::shared_ptr<AudioTake> take;
            {
                const juce::ScopedLock sl(takesLock);
                if (auto it = takes.find(id); it != takes.end())
                {
                    take = it->second;
                    takes.erase(it);
                }
            }

            if (take != nullptr && ! take->closed.load())
            {
                take->writer.reset();
                take->closeReason = "no audio arrived";
                take->closed.store(true);
            }
        }

        wait(writerPollMs);
    }
}

void AudioCapture::drain()
{
    if (fifo == nullptr)
        return;

    for (;;)
    {
        // Samples first: an event is always pushed before the samples it precedes, so any
        // event at or before these samples is already visible.
        const auto ready = fifo->getNumReady();
        const auto numEvents = eventFifo.getNumReady();

        const Event* next = nullptr;
        if (numEvents > 0)
        {
            int s1, n1, s2, n2;
            eventFifo.prepareToRead(1, s1, n1, s2, n2);
            next = &events[(size_t) (n1 > 0 ? s1 : s2)];
        }

        juce::int64 limit = ready;
        if (next != nullptr)
            limit = juce::jmin<juce::int64>(limit, next->position - readPosition);

        if (limit > 0)
        {
            const auto scope = fifo->read((int) limit);
            if (scope.blockSize1 > 0) writeToCurrent(scope.startIndex1, scope.blockSize1);
            if (scope.blockSize2 > 0) writeToCurrent(scope.startIndex2, scope.blockSize2);
            readPosition += limit;
            continue;
        }

        if (next != nullptr && next->position == readPosition)
        {
            const auto e = *next;
            eventFifo.finishedRead(1);
            applyEvent(e);
            continue;
        }

        break;
    }
}

void AudioCapture::writeToCurrent(int start, int count)
{
    if (current == nullptr || current->writer == nullptr)
        return;

    if (! current->writer->writeFromAudioSampleBuffer(fifoBuffer, start, count))
        current->writeFailed = true;

    current->samplesWritten += count;
}

void AudioCapture::applyEvent(const Event& e)
{
    if (e.type == Event::gap)
    {
        if (current == nullptr || current->writer == nullptr || e.takeId != current->id)
            return;

        auto remaining = e.gapSamples;
        while (remaining > 0)
        {
            const auto n = juce::jmin(remaining, silence.getNumSamples());
            if (! current->writer->writeFromAudioSampleBuffer(silence, 0, n))
                current->writeFailed = true;
            current->samplesWritten += n;
            current->samplesFilledWithSilence += n;
            remaining -= n;
        }
        return;
    }

    closeCurrent({});

    if (e.takeId == 0)
        return;

    std::shared_ptr<AudioTake> take;
    {
        const juce::ScopedLock sl(takesLock);
        if (auto it = takes.find(e.takeId); it != takes.end())
            take = it->second;
    }

    if (take == nullptr || take->closed.load())
        return;  // closed already, its samples are discarded

    if (take->sampleRate != sampleRate.load() || take->numChannels != numChannels.load())
    {
        take->writer.reset();
        take->closeReason = "audio format changed";
        take->closed.store(true);
        const juce::ScopedLock sl(takesLock);
        takes.erase(take->id);
        return;
    }

    take->firstBlockTicks = e.ticks;
    take->firstHostSample = e.hostSample;
    take->started.store(true);
    current = std::move(take);
}

void AudioCapture::closeCurrent(const juce::String& reason)
{
    if (current == nullptr)
        return;

    // Deleting the writer rewrites the WAV header with the final length.
    current->writer.reset();
    current->closeReason = reason;
    current->closed.store(true);

    const juce::ScopedLock sl(takesLock);
    takes.erase(current->id);
    current.reset();
}

void AudioCapture::closeAllTakes(const juce::String& reason)
{
    closeCurrent(reason);

    const juce::ScopedLock sl(takesLock);
    for (auto& [id, take] : takes)
    {
        juce::ignoreUnused(id);
        take->writer.reset();
        take->closeReason = reason;
        take->closed.store(true);
    }
    takes.clear();
}
