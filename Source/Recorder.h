#pragma once

#include "AudioCapture.h"
#include "Muxer.h"
#include "VideoCapture.h"
#include <vector>

/**
    Decides when a take starts and ends, and finishes each take.

    Inputs arrive as atomics: the Rec and AutoRec parameters from any thread, the host
    transport from the audio thread. A control thread polls them every 10 ms and does all the
    file work: opening the WAV writer, asking the camera thread to start or stop the MP4,
    writing the take's .log, deleting clips under a second. A worker thread then builds the final
    MP4 (camera H.264 + AAC from the WAV, aligned with the measured offset).

    A take that is stopping finishes on its own while the next one starts, so a stop followed
    by a quick start keeps both.

    AutoRec takes are debounced: a transport stop ends the take only after it lasted
    autoRecStopHoldSeconds, so stop and play bursts stay one take, and a take whose transport
    ran for less than minClipSeconds is dropped even if the hold made the file longer.
*/
class Recorder : private juce::Thread
{
public:
    enum class Follow { record = 0, play = 1 };

    /** video may be null (tests). Both must outlive the Recorder. */
    Recorder(AudioCapture& audio, VideoCapture* video);
    ~Recorder() override;

    /** Stops the take, waits for it to finish and stops the control thread. */
    void shutdown();

    //==========================================================================
    // Any thread

    void setManual(bool on) noexcept     { manual.store(on); }
    void setAutoRec(bool on) noexcept    { autoRec.store(on); }
    void setFollow(Follow f) noexcept    { follow.store((int) f); }

    /** Nothing records unless the editor is on screen or background recording is active.
        Closing the editor stops the take unless background recording is active. */
    void setEditorOpen(bool open) noexcept { editorOpen.store(open); }

    /** Set by the processor, on the message thread, once it opened the camera for AutoRec
        with the editor closed. Only AutoRec takes start in the background, never Rec. */
    void setBackgroundActive(bool on) noexcept { backgroundActive.store(on); }

    /** The AutoRec parameter is on and the transport asks for a take (Record or Play, as
        chosen). Atomics only. */
    bool autoRecWantsTake() const noexcept;

    /** The fixed folder, used when not following the Live set (or when the set is unknown). */
    void setFolder(const juce::File& folder);
    juce::File getFolder() const;

    /** When on (the default), each take goes to <folder of the open Live set>/DawCam. */
    void setFollowLiveSet(bool on) noexcept { followLiveSet.store(on); }
    bool getFollowLiveSet() const noexcept  { return followLiveSet.load(); }

    //==========================================================================
    // Settings, any thread. A take reads them when it starts.

    /** On (default): the camera records and each take ends as one MP4. Off: audio only. */
    void setSaveMp4(bool on) noexcept { saveMp4.store(on); }
    bool getSaveMp4() const noexcept  { return saveMp4.load(); }

    /** Off (default): the WAV and the .log are deleted once the MP4 with audio is built.
        They are kept anyway when the MP4 is off, or its audio could not be added: they are
        then the only copy of the audio, or the way to rebuild the take. */
    void setKeepLosslessAudio(bool on) noexcept { keepLosslessAudio.store(on); }
    bool getKeepLosslessAudio() const noexcept  { return keepLosslessAudio.load(); }

    /** Off (default): nothing records while the editor is closed. On: AutoRec also records
        with the editor closed, when the take folder is set (see hasChosenFolder). */
    void setRecordInBackground(bool on) noexcept { recordInBackground.store(on); }
    bool getRecordInBackground() const noexcept  { return recordInBackground.load(); }

    /** Settings: open each finished take in DawCam Editor. Off by default: with AutoRec a window
        would come up over the DAW after every song. */
    void setOpenTakesInEditor(bool on) noexcept { openTakesInEditor.store(on); }
    bool getOpenTakesInEditor() const noexcept  { return openTakesInEditor.load(); }

    /** The last take's MP4 once its audio is in (the mux is done), else an invalid File. Reads the disk. */
    juce::File getLastFinishedMp4() const;

    /** True when takes would go to a folder someone chose: one picked by hand, or the folder
        of the open Live set when following it. False for the built-in default folder.
        Reads Live's log: message or control thread only. */
    bool hasChosenFolder() const;

    /** Shown on the status pill when AutoRec did not record with the window closed. */
    void reportBackgroundRefused();

    /** An error for the status pill from the editor (message thread). */
    void reportError(const juce::String& message);

    void setMp4AudioCodec(Muxer::AudioCodec c) noexcept { mp4AudioCodec.store((int) c); }
    Muxer::AudioCodec getMp4AudioCodec() const noexcept { return (Muxer::AudioCodec) mp4AudioCodec.load(); }
    void setHostIsLive(bool isLive) noexcept { hostIsLive.store(isLive); }

    /** Where the next take would go. Reads Live's log: message or control thread only. */
    juce::File resolveFolder() const;

    /** Folder the last take went to, empty before the first one. */
    juce::File getLastTakeFolder() const;

    /** Clips shorter than this are deleted instead of kept. */
    static constexpr double minClipSeconds = 1.0;

    /** An AutoRec take keeps recording this long after the transport stops. Play again within
        it and the take goes on. The file ends with this much of whatever the bus played. */
    static constexpr double autoRecStopHoldSeconds = 3.0;

    struct Status
    {
        bool recording = false;
        bool automatic = false;   // the take was started by the transport
        bool isError = false;
        bool hostReportedRecording = false;
        bool hasPlayHead = false;
        juce::String message;     // "Ready", "Saved <name>", an error...
        juce::String lastBase;    // base name of the last saved take
    };
    Status getStatus() const;

    //==========================================================================
    // Audio thread

    /** Called once per block. hasPlayHead is false when the host gives no position. */
    void setTransport(bool hasPlayHead, bool playing, bool recording) noexcept;

private:
    struct Take
    {
        int id = 0;
        juce::File base;
        bool automatic = false;
        juce::int64 startTicks = 0;
        juce::int64 stopTicks = 0;
        juce::int64 lastWantedTicks = 0;   // AutoRec: the last time the transport asked for the take
        juce::uint32 stopSeq = 0;
        std::shared_ptr<AudioTake> audio;
        std::shared_ptr<VideoTake> video;
        juce::String audioError;

        // Settings as they were when the take started.
        bool wantsVideo = true;
        bool keepWav = false;
        Muxer::AudioCodec codec = Muxer::AudioCodec::aac;
    };

    class MuxJob;

    void run() override;
    bool wantRecording(bool& automatic) const;
    bool canHoldAutoTake() const noexcept;
    void startTake(bool automatic);
    void stopTake();
    void serviceFinishing();
    bool finishIfDone(Take& take);
    void writeLog(const Take& take, double audioSeconds, const juce::String& mp4Note);
    void setMessage(const juce::String& message, bool isError);
    void setMessageUnlessRecording(const juce::String& message, bool isError);

    AudioCapture& audio;
    VideoCapture* video;

    std::atomic<bool> manual { false }, autoRec { true }, editorOpen { false };
    std::atomic<bool> recordInBackground { false }, backgroundActive { false }, openTakesInEditor { false };
    std::atomic<bool> followLiveSet { true }, hostIsLive { false };
    std::atomic<bool> saveMp4 { true }, keepLosslessAudio { false };
    std::atomic<int> mp4AudioCodec { (int) Muxer::AudioCodec::aac };
    std::atomic<int> follow { (int) Follow::play };

    static constexpr juce::uint32 transportValid = 1, transportPlaying = 2, transportRecording = 4;
    std::atomic<juce::uint32> transport { 0 };
    std::atomic<bool> hostEverRecorded { false };

    // Control thread only.
    std::unique_ptr<Take> active;
    std::vector<std::unique_ptr<Take>> finishing;
    int nextTakeId = 1;
    juce::int64 autoStopSince = 0;   // when the transport stopped asking for the AutoRec take, 0 if it asks
    int activeFormatEpoch = 0;
    juce::File lastBase;
    juce::String startFailure;   // why the last start failed, so it is not retried every 10 ms
    std::atomic<bool> folderChanged { false };

    mutable juce::CriticalSection stateLock;
    juce::File folder;
    juce::File lastTakeFolder;
    Status status;

    // Declared last so it is destroyed first, while everything its jobs use still exists.
    juce::ThreadPool muxPool { juce::ThreadPoolOptions{}.withThreadName("DawCam mux").withNumberOfThreads(1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Recorder)
};
