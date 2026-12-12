#pragma once

#include <juce_core/juce_core.h>
#include <functional>

/**
    Builds the final MP4 of a take: the camera's H.264 stream copied as is (no re-encode)
    plus the take's WAV encoded to AAC, aligned with the measured offset.

    Runs on a worker thread, never on the audio, camera or control thread. Uses Media
    Foundation on Windows; on other platforms it fails with a message.
*/
namespace Muxer
{
    struct Result
    {
        bool ok = false;
        juce::String error;        // why it failed, when !ok
        juce::String description;  // e.g. "AAC 192 kbit/s, 48000 Hz, 2 ch"
    };

    /** How the WAV goes into the MP4. */
    enum class AudioCodec
    {
        aac,   // AAC 192 kbit/s, 44.1 or 48 kHz only, plays everywhere
        alac   // Apple Lossless, 24-bit, any rate: bit-exact to the WAV at 24-bit
    };

    /** videoMinusAudioSeconds is the take's measured offset: how much later the first video
        frame was captured than the first audio sample. Positive skips that much audio at the
        start, negative pads the audio start with silence. `out` is replaced. On failure `out`
        is deleted and the inputs are untouched. shouldAbort is polled between samples. */
    Result mux(const juce::File& videoOnly, const juce::File& wav, double videoMinusAudioSeconds,
               const juce::File& out, AudioCodec codec, const std::function<bool()>& shouldAbort);

    /** AAC only takes 44100 and 48000 Hz; ALAC takes any rate up to 384 kHz. */
    bool isSupportedSampleRate(double rate, AudioCodec codec) noexcept;
}
