#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

/**
    Finds where a take's audio sits inside another recording of the same music, for example the set
    rendered again from the DAW at higher quality. Cross-correlation at 4 kHz, so it is good to
    0.25 ms; the take's own audio is only the reference, it is never used in the result.
*/
namespace AudioAlign
{
    struct Match
    {
        bool found = false;
        double seconds = 0.0;      // other[t + seconds] matches take[t]; negative: the other starts later
        double correlation = 0.0;  // -1..1 at that point; above about 0.5 is the same music
        juce::String error;
    };

    /** Up to the first 60 s of `take` are matched against at most 30 min of `other`. Slow (a second
        or two): never call it from a UI or audio thread. */
    Match find(const juce::AudioBuffer<float>& take, double takeRate,
               const juce::AudioBuffer<float>& other, double otherRate);
}
