#include "FramePlayer.h"

FramePlayer::FramePlayer() : juce::Thread("DawCam preview")
{
    startThread();
}

FramePlayer::~FramePlayer()
{
    cancelPendingUpdate();
    stopThread(4000);
}

void FramePlayer::open(const juce::File& file)
{
    {
        const juce::ScopedLock sl(lock);
        pendingOpen = file;
        pendingSeek = 0.0;
    }
    playing = false;
    notify();
}

void FramePlayer::seek(double seconds)
{
    {
        const juce::ScopedLock sl(lock);
        pendingSeek = juce::jmax(0.0, seconds);
    }
    notify();
}

void FramePlayer::setPlaying(bool shouldPlay)
{
    playing = shouldPlay;
    notify();
}

FramePlayer::Info FramePlayer::getInfo() const
{
    const juce::ScopedLock sl(lock);
    return info;
}

juce::Image FramePlayer::getFrame() const
{
    const juce::ScopedLock sl(lock);
    return shown;
}

double FramePlayer::getFrameTime() const
{
    const juce::ScopedLock sl(lock);
    return shownTime;
}

void FramePlayer::publish(const juce::Image& frame, double seconds)
{
    // A copy: the decoder writes the next frame into its own image.
    auto copy = frame.createCopy();
    {
        const juce::ScopedLock sl(lock);
        shown = copy;
        shownTime = seconds;
    }
    triggerAsyncUpdate();
}

void FramePlayer::handleAsyncUpdate()
{
    if (onFrame != nullptr)
        onFrame();
}

void FramePlayer::run()
{
    std::unique_ptr<MediaIO::VideoReader> reader;
    juce::Image frame;
    double t = 0.0, length = 0.0;
    bool wasPlaying = false;
    double playFrom = 0.0;
    juce::uint32 playStartMs = 0;

    while (! threadShouldExit())
    {
        juce::File toOpen;
        double toSeek = -1.0;
        {
            const juce::ScopedLock sl(lock);
            std::swap(toOpen, pendingOpen);
            std::swap(toSeek, pendingSeek);
            pendingSeek = -1.0;
        }

        if (toOpen != juce::File())
        {
            reader = std::make_unique<MediaIO::VideoReader>();
            Info opened;
            opened.error = reader->open(toOpen);
            opened.open = opened.error.isEmpty();
            opened.width = reader->getWidth();
            opened.height = reader->getHeight();
            opened.duration = reader->getDurationSeconds();
            opened.fps = reader->getFrameRate();
            if (! opened.open)
                reader.reset();
            {
                const juce::ScopedLock sl(lock);
                info = opened;
                shown = {};
            }
            triggerAsyncUpdate();
        }

        if (reader == nullptr)
        {
            wait(-1);
            continue;
        }

        if (toSeek >= 0.0)
        {
            // From the key frame before, decode up to the frame that covers the time asked for.
            reader->seek(toSeek);
            bool got = false;
            while (reader->read(frame, t, length))
            {
                got = true;
                if (t + length > toSeek || threadShouldExit())
                    break;
            }
            if (got)
                publish(frame, t);
            wasPlaying = false;   // play restarts its clock from here
        }

        if (playing.load())
        {
            if (! wasPlaying)
            {
                wasPlaying = true;
                playFrom = getFrameTime();
                playStartMs = juce::Time::getMillisecondCounter();
            }
            if (! reader->read(frame, t, length))
            {
                playing = false;
                wasPlaying = false;
                triggerAsyncUpdate();
                continue;
            }
            const auto dueMs = playStartMs + (juce::uint32) juce::jmax(0.0, (t - playFrom) * 1000.0);
            const auto now = juce::Time::getMillisecondCounter();
            if (dueMs > now)
                wait((int) (dueMs - now));
            publish(frame, t);
        }
        else
        {
            wasPlaying = false;
            wait(-1);
        }
    }
}
