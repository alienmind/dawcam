#include "Recorder.h"
#include "Muxer.h"
#include "SessionLog.h"
#include "TakeFiles.h"

namespace
{
    constexpr int pollMs = 10;

    // A take whose audio thread stopped running (the host stopped calling processBlock) is
    // closed after this long, with the audio it got.
    constexpr double audioStallSeconds = 2.0;

    // The camera thread normally finalizes an MP4 in well under a second.
    constexpr double videoFinishTimeoutSeconds = 15.0;

    // On unload, a mux in progress gets this long to finish before it is stopped.
    constexpr int muxShutdownWaitMs = 20000;

    double secondsSince(juce::int64 ticks)
    {
        return juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - ticks);
    }

    juce::String formatMs(double seconds)
    {
        return juce::String(seconds * 1000.0, 1) + " ms";
    }
}

Recorder::Recorder(AudioCapture& a, VideoCapture* v)
    : juce::Thread("DawCam control"), audio(a), video(v)
{
    folder = TakeFiles::defaultFolder();
    status.message = "Ready";
    startThread();
}

Recorder::~Recorder()
{
    shutdown();
}

void Recorder::shutdown()
{
    if (isThreadRunning())
        stopThread(4000);

    if (active != nullptr)
        stopTake();

    const auto started = juce::Time::getHighResolutionTicks();
    while (! finishing.empty() && secondsSince(started) < 8.0)
    {
        serviceFinishing();
        juce::Thread::sleep(pollMs);
    }

    // Let a mux finish if it can; a stopped one keeps <base>_video.mp4 and the WAV.
    const auto muxStarted = juce::Time::getHighResolutionTicks();
    while (muxPool.getNumJobs() > 0 && secondsSince(muxStarted) * 1000.0 < muxShutdownWaitMs)
        juce::Thread::sleep(pollMs);
    muxPool.removeAllJobs(true, 5000);
}

juce::File Recorder::resolveFolder() const
{
    if (followLiveSet.load() && hostIsLive.load())
    {
        const auto set = TakeFiles::liveSetFolder();
        if (set != juce::File())
            return set.getChildFile(TakeFiles::takesSubfolder);
    }
    return getFolder();
}

bool Recorder::hasChosenFolder() const
{
    // setOutputFolder turns following off, so a fixed folder was chosen by hand.
    if (! followLiveSet.load())
        return true;
    return hostIsLive.load() && TakeFiles::liveSetFolder() != juce::File();
}

void Recorder::reportError(const juce::String& message)
{
    setMessage(message, true);
}

void Recorder::reportBackgroundRefused()
{
    setMessage("AutoRec did not record with the window closed: choose a take folder or save the Live set", true);
}

juce::File Recorder::getLastFinishedMp4() const
{
    juce::File base;
    {
        const juce::ScopedLock sl(stateLock);
        if (status.lastBase.isEmpty())
            return {};
        base = lastTakeFolder.getChildFile(status.lastBase);
    }
    // While the mux runs the camera's _video.mp4 is still there and the MP4 is half written.
    const auto mp4 = base.withFileExtension("mp4");
    return mp4.existsAsFile() && ! TakeFiles::videoOnlyFile(base).exists() ? mp4 : juce::File();
}

juce::File Recorder::getLastTakeFolder() const
{
    const juce::ScopedLock sl(stateLock);
    return lastTakeFolder;
}

//==============================================================================
class Recorder::MuxJob : public juce::ThreadPoolJob
{
public:
    MuxJob(Recorder& r, juce::File videoOnlyIn, juce::File wavIn, double offset, juce::File base,
           Muxer::AudioCodec codecIn, bool keepWavIn)
        : juce::ThreadPoolJob("DawCam mux " + base.getFileName()), owner(r),
          videoOnly(std::move(videoOnlyIn)), wav(std::move(wavIn)), offsetSeconds(offset), baseFile(std::move(base)),
          codec(codecIn), keepWav(keepWavIn)
    {
    }

    JobStatus runJob() override
    {
        const auto finalMp4 = baseFile.withFileExtension("mp4");
        SessionLog::write("mux " + baseFile.getFileName() + ": start");
        const auto result = Muxer::mux(videoOnly, wav, offsetSeconds, finalMp4, codec, [this] { return shouldExit(); });

        SessionLog::write("mux " + baseFile.getFileName() + ": " + (result.ok ? juce::String("done") : "failed, " + result.error));

        juce::String note;
        if (result.ok)
        {
            videoOnly.deleteFile();
            owner.setMessageUnlessRecording("Saved " + baseFile.getFileName(), false);

            // Settings: the MP4 now holds everything, so the sources can go.
            if (! keepWav)
            {
                wav.deleteFile();
                baseFile.withFileExtension("log").deleteFile();
                return jobHasFinished;
            }

            note = "MP4 audio: " + result.description + ", from the WAV, aligned with the offset above.";
        }
        else
        {
            note = "MP4 audio: not added (" + result.error + "). The video alone is "
                 + videoOnly.getFileName() + "; place the WAV with the offset above.";
            owner.setMessageUnlessRecording("Saved " + baseFile.getFileName() + " - MP4 without audio: " + result.error, true);
        }

        baseFile.withFileExtension("log").appendText(note + "\r\n");
        return jobHasFinished;
    }

private:
    Recorder& owner;
    juce::File videoOnly, wav;
    double offsetSeconds;
    juce::File baseFile;
    Muxer::AudioCodec codec;
    bool keepWav;
};

void Recorder::setMessageUnlessRecording(const juce::String& message, bool isError)
{
    const juce::ScopedLock sl(stateLock);
    if (status.recording)
        return;
    status.message = message;
    status.isError = isError;
}

void Recorder::setFolder(const juce::File& f)
{
    {
        const juce::ScopedLock sl(stateLock);
        folder = f;
    }
    folderChanged.store(true);
}

juce::File Recorder::getFolder() const
{
    const juce::ScopedLock sl(stateLock);
    return folder;
}

Recorder::Status Recorder::getStatus() const
{
    const juce::ScopedLock sl(stateLock);
    auto s = status;
    s.hostReportedRecording = hostEverRecorded.load();
    s.hasPlayHead = (transport.load() & transportValid) != 0;
    return s;
}

void Recorder::setMessage(const juce::String& message, bool isError)
{
    const juce::ScopedLock sl(stateLock);
    status.message = message;
    status.isError = isError;
}

void Recorder::setTransport(bool hasPlayHead, bool playing, bool recording) noexcept
{
    juce::uint32 bits = 0;
    if (hasPlayHead)
    {
        bits |= transportValid;
        if (playing)   bits |= transportPlaying;
        if (recording) bits |= transportRecording;
    }
    transport.store(bits);

    if (recording && ! hostEverRecorded.load())
        hostEverRecorded.store(true);
}

//==============================================================================
bool Recorder::wantRecording(bool& automatic) const
{
    automatic = false;

    // With the window closed only AutoRec records, and only once the processor opened the
    // camera for it (Settings > record with the window closed).
    const bool open = editorOpen.load();
    if (! open && ! backgroundActive.load())
        return false;

    if (open && manual.load())
        return true;

    automatic = autoRecWantsTake();
    return automatic;
}

bool Recorder::canHoldAutoTake() const noexcept
{
    // Only a transport stop is held. AutoRec switched off, or the editor closing without
    // background recording, ends the take at once.
    return autoRec.load() && (editorOpen.load() || backgroundActive.load());
}

bool Recorder::autoRecWantsTake() const noexcept
{
    if (! autoRec.load())
        return false;

    const auto bits = transport.load();
    if ((bits & transportValid) == 0)
        return false;

    const bool playing = (bits & transportPlaying) != 0;
    const bool recording = (bits & transportRecording) != 0;

    // Follow::record needs both: some hosts keep the record flag set while stopped.
    return (Follow) follow.load() == Follow::record ? (playing && recording) : playing;
}

void Recorder::run()
{
    while (! threadShouldExit())
    {
        if (folderChanged.exchange(false))
            startFailure.clear();

        bool automatic = false;
        bool want = wantRecording(automatic);

        if (active != nullptr && active->automatic)
        {
            if (want)
            {
                active->lastWantedTicks = juce::Time::getHighResolutionTicks();
                autoStopSince = 0;
            }
            else if (canHoldAutoTake())
            {
                // Debounce: the take ends only once the transport stayed stopped for the hold.
                if (autoStopSince == 0)
                    autoStopSince = juce::Time::getHighResolutionTicks();
                want = secondsSince(autoStopSince) < autoRecStopHoldSeconds;
            }
            else
            {
                autoStopSince = 0;
            }
        }
        if (active == nullptr)
            autoStopSince = 0;

        // A new sample rate or channel count needs a new WAV. The next pass starts it.
        if (active != nullptr && audio.getFormatEpoch() != activeFormatEpoch)
        {
            SessionLog::write("take " + active->base.getFileName() + ": audio format changed, stopping");
            stopTake();
        }

        if (! want)
            startFailure.clear();

        if (want && active == nullptr && startFailure.isEmpty())
            startTake(automatic);
        else if (! want && active != nullptr)
        {
            SessionLog::write("take " + active->base.getFileName() + ": stop ("
                              + juce::String(autoStopSince != 0 ? "transport stopped for the hold" : "Rec off, AutoRec off or window closed") + ")");
            stopTake();
        }

        serviceFinishing();
        wait(pollMs);
    }
}

void Recorder::startTake(bool automatic)
{
    const auto outFolder = resolveFolder();
    {
        const juce::ScopedLock sl(stateLock);
        lastTakeFolder = outFolder;
    }

    if (! outFolder.isDirectory())
    {
        const auto result = outFolder.createDirectory();
        if (result.failed())
        {
            startFailure = "Cannot create " + outFolder.getFullPathName() + ": " + result.getErrorMessage();
            setMessage(startFailure, true);
            return;
        }
    }

    auto take = std::make_unique<Take>();
    take->id = nextTakeId++;
    take->automatic = automatic;
    take->wantsVideo = saveMp4.load();
    take->keepWav = keepLosslessAudio.load() || ! take->wantsVideo;
    take->codec = getMp4AudioCodec();
    take->base = TakeFiles::uniqueBase(outFolder, TakeFiles::baseNameFor(juce::Time::getCurrentTime(), TakeFiles::currentSetName(hostIsLive.load())), lastBase);
    take->startTicks = juce::Time::getHighResolutionTicks();
    take->lastWantedTicks = take->startTicks;
    lastBase = take->base;

    activeFormatEpoch = audio.getFormatEpoch();
    const auto rate = audio.getSampleRate();
    const auto channels = audio.getNumChannels();

    if (rate > 0.0 && channels > 0)
    {
        auto wavFile = take->base.withFileExtension("wav");
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(wavFile);

        if (static_cast<juce::FileOutputStream*>(stream.get())->openedOk())
        {
            juce::WavAudioFormat wav;
            // 32 bits in a WAV writer means IEEE float.
            std::unique_ptr<juce::AudioFormatWriter> writer(
                wav.createWriterFor(stream.get(), rate, (unsigned int) channels, 32, {}, 0));

            if (writer != nullptr)
            {
                stream.release();  // the writer owns it now

                auto at = std::make_shared<AudioTake>();
                at->id = take->id;
                at->file = wavFile;
                at->sampleRate = rate;
                at->numChannels = channels;
                at->writer = std::move(writer);
                take->audio = at;

                audio.registerTake(at);
                audio.requestTake(take->id);
            }
            else
            {
                take->audioError = "WAV writer refused " + juce::String(rate) + " Hz";
            }
        }
        else
        {
            take->audioError = "cannot write " + wavFile.getFullPathName();
        }
    }
    else
    {
        take->audioError = "audio is not running";
    }

    if (video != nullptr && take->wantsVideo)
    {
        take->video = std::make_shared<VideoTake>();
        take->video->file = TakeFiles::videoOnlyFile(take->base);
        video->startRecording(take->video);
    }

    if (take->audio == nullptr && take->video == nullptr)
    {
        startFailure = "Cannot record: " + take->audioError;
        setMessage(startFailure, true);
        SessionLog::write("take " + take->base.getFileName() + ": " + startFailure);
        return;
    }

    SessionLog::write("take " + take->base.getFileName() + ": start (" + (automatic ? "AutoRec" : "Rec") + ", "
                      + (take->audio != nullptr ? juce::String(rate, 0) + " Hz" : "no audio: " + take->audioError) + ", "
                      + (take->video != nullptr ? "video" : "no video") + ") in " + outFolder.getFullPathName());

    {
        const juce::ScopedLock sl(stateLock);
        status.recording = true;
        status.automatic = automatic;
        status.message = "REC";
        status.isError = false;
    }

    active = std::move(take);
}

void Recorder::stopTake()
{
    if (active == nullptr)
        return;

    active->stopSeq = audio.requestTake(0);
    active->stopTicks = juce::Time::getHighResolutionTicks();

    if (active->video != nullptr && video != nullptr)
        video->stopRecording(active->video);

    {
        const juce::ScopedLock sl(stateLock);
        status.recording = false;
        status.automatic = false;
        status.message = "Saving...";
        status.isError = false;
    }

    finishing.push_back(std::move(active));
}

void Recorder::serviceFinishing()
{
    for (auto it = finishing.begin(); it != finishing.end();)
    {
        if (finishIfDone(**it))
            it = finishing.erase(it);
        else
            ++it;
    }
}

bool Recorder::finishIfDone(Take& take)
{
    const auto sinceStop = juce::Time::highResolutionTicksToSeconds(juce::Time::getHighResolutionTicks() - take.stopTicks);

    if (take.audio != nullptr && ! take.audio->closed.load())
    {
        const bool seen = audio.hasAudioThreadSeen(take.stopSeq);

        // Started and seen: the switch event is in the FIFO and the writer closes it soon.
        if ((! take.audio->started.load() && seen) || (! seen && sinceStop > audioStallSeconds))
            audio.forceClose(take.id);

        return false;
    }

    bool videoTimedOut = false;
    if (take.video != nullptr && ! take.video->closed.load())
    {
        if (sinceStop < videoFinishTimeoutSeconds)
            return false;
        videoTimedOut = true;
    }

    const auto audioSeconds = (take.audio != nullptr && take.audio->sampleRate > 0.0)
                                ? (double) take.audio->samplesWritten / take.audio->sampleRate : 0.0;
    const auto videoFrames = (take.video != nullptr && ! videoTimedOut) ? take.video->framesWritten : 0;
    const auto videoSeconds = videoFrames > 0 ? take.video->durationSeconds : 0.0;

    auto length = juce::jmax(audioSeconds, videoSeconds);
    if (length <= 0.0)
        length = juce::Time::highResolutionTicksToSeconds(take.stopTicks - take.startTicks);

    // AutoRec: the hold adds seconds after the stop, so judge by how long the transport ran.
    if (take.automatic)
        length = juce::jmin(length, juce::Time::highResolutionTicksToSeconds(take.lastWantedTicks - take.startTicks));

    if (length < minClipSeconds)
    {
        if (take.audio != nullptr) take.audio->file.deleteFile();
        if (take.video != nullptr && ! videoTimedOut) take.video->file.deleteFile();
        setMessage("Dropped a " + juce::String(juce::roundToInt(length * 1000.0)) + " ms clip", false);
        SessionLog::write("take " + take.base.getFileName() + ": dropped, " + juce::String(length, 2) + " s");
        return true;
    }

    if (take.audio != nullptr && take.audio->samplesWritten == 0)
        take.audio->file.deleteFile();

    juce::StringArray problems;
    if (take.audio == nullptr)
        problems.add("no audio: " + take.audioError);
    else if (take.audio->samplesWritten == 0)
        problems.add("no audio: " + take.audio->closeReason);
    else if (take.audio->writeFailed)
        problems.add("WAV write failed");

    if (take.video == nullptr)
    {
        if (take.wantsVideo)
            problems.add("no video");
    }
    else if (videoTimedOut)
        problems.add("video did not finish");
    else if (videoFrames == 0 || take.video->error.isNotEmpty())
        problems.add("video: " + (take.video->error.isNotEmpty() ? take.video->error : juce::String("no frames")));

    // The final MP4: the camera's video plus the WAV as AAC, built on the mux thread. Without
    // usable audio the video-only file simply becomes the MP4.
    const bool hasVideo = take.video != nullptr && ! videoTimedOut && videoFrames > 0;
    const bool hasAudio = take.audio != nullptr && take.audio->samplesWritten > 0;
    const auto finalMp4 = take.base.withFileExtension("mp4");
    bool muxQueued = false;
    double muxOffset = 0.0;
    juce::String mp4Note;

    if (hasVideo)
    {
        if (hasAudio && Muxer::isSupportedSampleRate(take.audio->sampleRate, take.codec) && take.audio->numChannels <= 2)
        {
            muxOffset = juce::Time::highResolutionTicksToSeconds(take.video->firstFrameTicks - take.audio->firstBlockTicks);
            muxQueued = true;
        }
        else
        {
            take.video->file.moveFileTo(finalMp4);
            mp4Note = ! hasAudio ? "MP4 audio: none (no audio was recorded)."
                                 : take.codec == Muxer::AudioCodec::alac
                                       ? "MP4 audio: not added (ALAC here takes mono or stereo). Use the WAV."
                                       : "MP4 audio: not added (AAC needs 44100 or 48000 Hz, mono or stereo; "
                                         "Settings > Lossless takes any rate). Use the WAV.";
        }
    }

    SessionLog::write("take " + take.base.getFileName() + ": closed, audio " + juce::String(audioSeconds, 2) + " s, video "
                      + juce::String(videoFrames) + " frames" + (problems.isEmpty() ? juce::String() : ", " + problems.joinIntoString(", "))
                      + (muxQueued ? ", mux queued" : ""));

    // The .log first: the mux job appends its result to it, or deletes it (Settings).
    writeLog(take, audioSeconds, mp4Note);
    if (muxQueued)
        muxPool.addJob(new MuxJob(*this, take.video->file, take.audio->file, muxOffset, take.base,
                                  take.codec, take.keepWav), true);

    {
        const juce::ScopedLock sl(stateLock);
        status.lastBase = take.base.getFileName();
    }

    if (! problems.isEmpty())
        setMessage("Saved " + take.base.getFileName() + " - " + problems.joinIntoString(", "), true);
    else if (muxQueued)
        setMessage("Adding audio to " + finalMp4.getFileName() + "...", false);
    else
        setMessage("Saved " + take.base.getFileName(), false);

    return true;
}

void Recorder::writeLog(const Take& take, double audioSeconds, const juce::String& mp4Note)
{
    juce::StringArray lines;
    lines.add("DawCam " DAWCAM_VERSION " take " + take.base.getFileName());
    lines.add("Started by: " + juce::String(take.automatic ? "host transport (AutoRec)" : "Rec button"));
    lines.add("");

    const auto* a = take.audio.get();
    const bool hasAudio = a != nullptr && a->samplesWritten > 0;
    if (hasAudio)
    {
        lines.add("Audio: " + a->file.getFileName() + ", " + juce::String(a->sampleRate, 0) + " Hz, "
                  + juce::String(a->numChannels) + " ch, 32-bit float, "
                  + juce::String(a->samplesWritten) + " samples (" + juce::String(audioSeconds, 3) + " s)");
        if (a->firstHostSample >= 0)
            lines.add("  Host timeline position of the first sample: " + juce::String(a->firstHostSample) + " samples");
        if (a->samplesFilledWithSilence > 0)
            lines.add("  Silence inserted for dropped blocks: " + juce::String(a->samplesFilledWithSilence) + " samples");
        if (a->writeFailed)
            lines.add("  Some audio could not be written to disk");
    }
    else
    {
        lines.add("Audio: none (" + (a != nullptr ? a->closeReason : take.audioError) + ")");
    }

    const auto* v = take.video.get();
    const bool hasVideo = v != nullptr && v->closed.load() && v->framesWritten > 0;
    if (hasVideo)
    {
        lines.add("Video: " + take.base.withFileExtension("mp4").getFileName() + ", " + juce::String(v->width) + "x" + juce::String(v->height)
                  + ", " + juce::String(v->fps, 2) + " fps, H.264 " + juce::String(v->bitrate / 1.0e6, 1) + " Mbit/s, "
                  + juce::String(v->framesWritten) + " frames (" + juce::String(v->durationSeconds, 3) + " s)");
        lines.add("  First frame clock: " + v->clockSource);
        if (v->error.isNotEmpty())
            lines.add("  Problem: " + v->error);
    }
    else
    {
        lines.add("Video: none (" + (v == nullptr ? juce::String(take.wantsVideo ? "no camera" : "off in Settings") : v->error.isNotEmpty() ? v->error : juce::String("not finished")) + ")");
    }

    if (hasAudio && hasVideo)
    {
        const auto offset = juce::Time::highResolutionTicksToSeconds(v->firstFrameTicks - a->firstBlockTicks);
        lines.add("");
        lines.add("Offset: video_start_minus_audio_start_ms = " + juce::String(offset * 1000.0, 1));
        if (offset >= 0.0)
            lines.add("To align: place the video " + formatMs(offset) + " later than the WAV on the timeline.");
        else
            lines.add("To align: place the video " + formatMs(-offset) + " earlier than the WAV on the timeline.");
        lines.add("Audio time is when the host handed the first block to the plugin. It does not include");
        lines.add("the audio output latency. Video time is the clock named above. Treat it as accurate to");
        lines.add("about one audio buffer plus one video frame.");
    }

    if (mp4Note.isNotEmpty())
    {
        lines.add("");
        lines.add(mp4Note);
    }
    else if (hasVideo && hasAudio)
    {
        lines.add("");
    }

    take.base.withFileExtension("log").replaceWithText(lines.joinIntoString("\r\n") + "\r\n");
}
