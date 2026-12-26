#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_graphics/juce_graphics.h>
#include <functional>
#include <memory>

/**
    Reading and writing whole files for the take editor, with Media Foundation on Windows. Each
    object belongs to the thread that made it: COM and Media Foundation are started per thread.

    Decoding a file goes through Media Foundation's file decoders, not a camera driver: the
    IMFSourceReader trouble in doc/FACTS.md was the camera's source reader with system memory
    frames, a different path.
*/
namespace MediaIO
{
    /** Decodes a video's frames to 32-bit images, in order, from any point. */
    class VideoReader
    {
    public:
        VideoReader();
        ~VideoReader();

        /** Opens the first video stream. Empty string on success, else why not. */
        juce::String open(const juce::File& file);

        int getWidth() const noexcept;
        int getHeight() const noexcept;
        double getDurationSeconds() const noexcept;
        double getFrameRate() const noexcept;

        /** Jumps to the key frame at or before `seconds`; the next read() returns frames from there. */
        bool seek(double seconds);

        /** The next frame, its time from the first frame and its length, in seconds. False at the end
            or on an error (then getError() says which). The image is reused when it has the right size. */
        bool read(juce::Image& frame, double& seconds, double& durationSeconds);

        juce::String getError() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    /** Encodes images to an H.264 MP4 with no audio. */
    class VideoWriter
    {
    public:
        VideoWriter();
        ~VideoWriter();

        juce::String open(const juce::File& file, int width, int height, double frameRate);

        /** `frame` must be width x height. Times in seconds from the start. */
        juce::String write(const juce::Image& frame, double seconds, double durationSeconds);

        juce::String finish();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    /** Reads audio (WAV, AIFF, FLAC, MP3, M4A, the audio of an MP4, ...) to floats: `maxSeconds`
        from `startSeconds`. A negative start pads the front with silence. Empty string on success. */
    juce::String readAudio(const juce::File& file, juce::AudioBuffer<float>& out, double& sampleRate,
                           double startSeconds = 0.0, double maxSeconds = 4.0 * 3600.0);

    /** Decodes the first audio track of `in` (the AAC or ALAC of an MP4) to a 32-bit float WAV,
        streamed, so a long take never sits in memory. `out` is replaced only when it all worked; on
        failure or abort nothing is left behind. progress gets 0..1, shouldAbort is polled per
        packet; both may be null. Empty string on success, else why not. */
    juce::String extractAudio(const juce::File& in, const juce::File& out,
                              const std::function<void(double)>& progress, const std::function<bool()>& shouldAbort);
}
