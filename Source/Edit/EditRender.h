#pragma once

#include "EditModel.h"
#include <functional>

/**
    Writes an edited copy of a take: the picture re-encoded with the title, picture and fades drawn
    in, the sound from the take or from another file, faded the same way. The take is never changed.
    Runs on a worker thread: it decodes and encodes every frame.
*/
namespace EditRender
{
    struct Result
    {
        bool ok = false;
        juce::String error;
        juce::String description;   // what was written, for the status line
    };

    /** Where the take's own sound comes from, best first, and where in it the first video frame is. */
    struct TakeAudio
    {
        juce::File file;            // the take's WAV, or the MP4 itself
        double startSeconds = 0.0;  // in `file`, the time of the first video frame
        bool lossless = false;
    };

    /** `<base>.wav` with the offset its `.log` gives, else the MP4's own audio track. */
    TakeAudio findTakeAudio(const juce::File& take);

    /** The offset line a take's .log has: "video_start_minus_audio_start_ms = 512.3" gives 0.5123 s.
        Returns false when the line is not there. */
    bool offsetFromLog(const juce::String& logText, double& seconds);

    /** "<name>_edit.mp4" next to the take, "_edit_2" and so on when that exists. */
    juce::File defaultOutput(const juce::File& take);

    /** progress gets 0..1. shouldAbort is polled between frames. `out` is replaced; on failure it is
        deleted and nothing else is left behind. */
    Result render(const Edit::Settings& settings, const juce::File& take, const juce::File& out,
                  const std::function<void(double)>& progress, const std::function<bool()>& shouldAbort);
}
