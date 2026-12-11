#pragma once

#include "AudioCapture.h"
#include "VideoCapture.h"
#include <vector>

/**
    Decides when a take starts and ends, and finishes each take.

    Inputs arrive as atomics: the Rec and AutoRec parameters from any thread, the host
    transport from the audio thread. A control thread polls them every 10 ms and does all the
    file work: opening the WAV writer, asking the camera thread to start or stop the MP4,
    writing the sidecar, deleting clips under a second. A worker thread then builds the final
    MP4 (camera H.264 + AAC from the WAV, aligned with the measured offset).

    A take that is stopping finishes on its own while the next one starts, so a stop followed
    by a quick start keeps both.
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

    /** Nothing records unless the editor is on screen. Closing it stops the take. */
    void setEditorOpen(bool open) noexcept { editorOpen.store(open); }

    /** The fixed folder, used when not following the Live set (or when the set is unknown). */
    void setFolder(const juce::File& folder);
    juce::File getFolder() const;

    /** When on (the default), each take goes to <folder of the open Live set>/LiveCam. */
    void setFollowLiveSet(bool on) noexcept { followLiveSet.store(on); }
    bool getFollowLiveSet() const noexcept  { return followLiveSet.load(); }
    void setHostIsLive(bool isLive) noexcept { hostIsLive.store(isLive); }

    /** Where the next take would go. Reads Live's log: message or control thread only. */
    juce::File resolveFolder() const;

    /** Folder the last take went to, empty before the first one. */
    juce::File getLastTakeFolder() const;

    /** Clips shorter than this are deleted instead of kept. */
    static constexpr double minClipSeconds = 1.0;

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
        juce::uint32 stopSeq = 0;
        std::shared_ptr<AudioTake> audio;
        std::shared_ptr<VideoTake> video;
        juce::String audioError;
    };

    class MuxJob;

    void run() override;
    bool wantRecording(bool& automatic) const;
    void startTake(bool automatic);
    void stopTake();
    void serviceFinishing();
    bool finishIfDone(Take& take);
    void writeSidecar(const Take& take, double audioSeconds, const juce::String& mp4Note);
    void setMessage(const juce::String& message, bool isError);
    void setMessageUnlessRecording(const juce::String& message, bool isError);

    AudioCapture& audio;
    VideoCapture* video;

    std::atomic<bool> manual { false }, autoRec { true }, editorOpen { false };
    std::atomic<bool> followLiveSet { true }, hostIsLive { false };
    std::atomic<int> follow { (int) Follow::play };

    static constexpr juce::uint32 transportValid = 1, transportPlaying = 2, transportRecording = 4;
    std::atomic<juce::uint32> transport { 0 };
    std::atomic<bool> hostEverRecorded { false };

    // Control thread only.
    std::unique_ptr<Take> active;
    std::vector<std::unique_ptr<Take>> finishing;
    int nextTakeId = 1;
    int activeFormatEpoch = 0;
    juce::File lastBase;
    juce::String startFailure;   // why the last start failed, so it is not retried every 10 ms
    std::atomic<bool> folderChanged { false };

    mutable juce::CriticalSection stateLock;
    juce::File folder;
    juce::File lastTakeFolder;
    Status status;

    // Declared last so it is destroyed first, while everything its jobs use still exists.
    juce::ThreadPool muxPool { juce::ThreadPoolOptions{}.withThreadName("LiveCam mux").withNumberOfThreads(1) };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Recorder)
};
