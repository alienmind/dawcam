#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <map>
#include <memory>

/**
    One take's WAV file, as seen by the writer thread.

    The control thread creates it, opens the writer and registers it. From then on only the
    writer thread touches `writer`. The fields below `closed` are written by the writer thread
    before it sets `closed`, so they are safe to read once `closed` is true.
*/
struct AudioTake
{
    int id = 0;
    juce::File file;
    double sampleRate = 0.0;
    int numChannels = 0;
    std::unique_ptr<juce::AudioFormatWriter> writer;

    std::atomic<bool> started { false };
    std::atomic<bool> closed { false };

    // Valid once closed.
    juce::int64 firstBlockTicks = 0;      // Time::getHighResolutionTicks() at the first block's processBlock
    juce::int64 firstHostSample = -1;     // host timeline position of the first sample, -1 if unknown
    juce::int64 samplesWritten = 0;       // includes inserted silence
    juce::int64 samplesFilledWithSilence = 0;
    bool writeFailed = false;
    juce::String closeReason;
};

/**
    Moves audio from the host's audio thread to WAV files without blocking it.

    The audio thread pushes samples into a preallocated AbstractFifo and pushes take changes
    and gaps into a second small FIFO of events. A writer thread polls both every few
    milliseconds. The audio thread never locks, allocates, signals or touches a file.
    Threads keep the default priority (raising or lowering them could disturb the host);
    the large FIFO absorbs any delay in the writer.

    Which take the audio belongs to is decided on the audio thread at a block boundary, from
    one atomic word written by the control thread (`requestTake`). Every take change is an
    event stamped with the sample position in the FIFO stream, so a stop followed at once by a
    start splits cleanly between two files and loses nothing.

    If the FIFO is full the block is dropped, and a gap event later makes the writer insert the
    same number of zeros, so the WAV keeps its length and stays aligned with the video.
*/
class AudioCapture : private juce::Thread
{
public:
    AudioCapture();
    ~AudioCapture() override;

    /** Host thread, while processBlock is not running (prepareToPlay). Closes the take that
        is being written if the format changes. */
    void prepare(double sampleRate, int numChannels);

    double getSampleRate() const noexcept { return sampleRate.load(); }
    int getNumChannels() const noexcept { return numChannels.load(); }

    /** Bumped every time prepare() changes the format. A take started before must end. */
    int getFormatEpoch() const noexcept { return formatEpoch.load(); }

    //==========================================================================
    // Control thread

    /** The take must already have an open writer with this capture's format. */
    void registerTake(std::shared_ptr<AudioTake> take);

    /** Ask the audio thread to send the following blocks to this take id, or 0 for none.
        Returns the request sequence number, for hasAudioThreadSeen(). */
    juce::uint32 requestTake(int takeId) noexcept;

    /** True once the audio thread has finished a whole block after the given request. */
    bool hasAudioThreadSeen(juce::uint32 requestSeq) const noexcept;

    /** Closes a take whose audio will never end through an event: one that never started,
        once the audio thread has seen a later request, or one the audio thread stopped
        feeding (the host stopped calling processBlock). The writer drains first, so audio
        already in the FIFO is kept. */
    void forceClose(int takeId);

    /** Blocks dropped because the FIFO was full, since load. */
    juce::int64 getDroppedSamples() const noexcept { return droppedSamples.load(); }

    //==========================================================================
    // Audio thread

    /** hostSample is the host timeline position of the block, or -1. */
    void push(const float* const* channels, int numInputChannels, int numSamples,
              juce::int64 hostSample) noexcept;

private:
    struct Event
    {
        enum Type { switchTake, gap };
        Type type = switchTake;
        juce::int64 position = 0;  // in the stream of samples pushed to the FIFO
        int takeId = 0;
        juce::int64 ticks = 0;
        juce::int64 hostSample = -1;
        int gapSamples = 0;
    };

    void run() override;
    void drain();
    void applyEvent(const Event&);
    void writeToCurrent(int start, int count);
    void closeCurrent(const juce::String& reason);
    void allocate(double rate, int channels);
    void closeAllTakes(const juce::String& reason);

    // Generous on purpose: the writer may be starved for seconds while the host is busy. The audio thread never waits for it. 30 s of stereo float at 48 kHz is
    // about 11 MB.
    static constexpr double fifoSeconds = 30.0;
    static constexpr int eventCapacity = 256;

    std::atomic<double> sampleRate { 0.0 };
    std::atomic<int> numChannels { 0 };
    std::atomic<int> formatEpoch { 0 };

    juce::AudioBuffer<float> fifoBuffer;
    std::unique_ptr<juce::AbstractFifo> fifo;
    std::array<Event, eventCapacity> events;
    juce::AbstractFifo eventFifo { eventCapacity };

    // Packed (sequence << 32) | takeId, so the audio thread reads both in one load.
    std::atomic<juce::uint64> request { 0 };
    std::atomic<juce::uint32> ackSeq { 0 };

    // Audio thread only (and prepare, while audio is stopped).
    int appliedTake = 0;
    juce::int64 writePosition = 0;
    juce::int64 pendingGap = 0;

    // Writer thread only.
    juce::int64 readPosition = 0;
    std::shared_ptr<AudioTake> current;
    juce::AudioBuffer<float> silence;

    std::atomic<juce::int64> droppedSamples { 0 };

    juce::CriticalSection takesLock;  // never taken by the audio thread
    std::map<int, std::shared_ptr<AudioTake>> takes;
    std::map<int, bool> forceCloseRequests;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(AudioCapture)
};
