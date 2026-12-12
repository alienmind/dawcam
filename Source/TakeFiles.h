#pragma once

#include <juce_core/juce_core.h>

namespace TakeFiles
{
    /** "livecam_YYYYMMDD_HHMMSS", the same pattern as the Max for Live device. */
    juce::String baseNameFor(juce::Time time);

    /** folder/base, with _2, _3 ... appended until none of base.wav, base.mp4 and base.log
        (or an older base.txt) exist and the name differs from `previous`. Two takes in the same second must not
        share a name, or the second would overwrite the first. */
    juce::File uniqueBase(const juce::File& folder, const juce::String& base, const juce::File& previous);

    /** Default output folder when none is chosen: Videos/LiveCam. */
    juce::File defaultFolder();

    /** The camera writes here during the take; the muxed base.mp4 replaces it afterwards. */
    juce::File videoOnlyFile(const juce::File& base);

    /** The folder of the set Ableton Live has open, or an invalid File when unknown (another
        host, a new unsaved set, a template). Live tells plugins nothing about the set, so this
        reads the last `Loading document "..."` line of the newest Live Log.txt. A set saved
        for the first time with Save As is only seen after it is opened again.
        Reads files: never call it from the audio thread. */
    juce::File liveSetFolder();

    /** Same, from a given log text. For tests. */
    juce::File liveSetFolderFromLog(const juce::String& logText);

    /** Subfolder of the set folder that takes go to. */
    inline const char* const takesSubfolder = "LiveCam";
}
