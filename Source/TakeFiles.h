#pragma once

#include <juce_core/juce_core.h>

namespace TakeFiles
{
    /** "<set>_YYYYMMDD_HHMMSS", or "dawcam_YYYYMMDD_HHMMSS" when the set name is empty. The set name
        is made a legal file name and cut to 60 characters. */
    juce::String baseNameFor(juce::Time time, const juce::String& setName = {});

    /** The name of the set or project the host has open, from its main window title, for example
        "Piano* - Ableton Live 12 Suite" -> "Piano". Empty when the title names no known host, or the
        project is untitled. Only Live's title was seen (2026-12-12); the other hosts are guesses. */
    juce::String setNameFromWindowTitle(const juce::String& title);

    /** The title of this process's main window (the host's), or empty. Windows only for now.
        Safe off the message thread: it reads the title without sending the window a message. */
    juce::String hostWindowTitle();

    /** The set name for a take: the host window title first (it sees a Save As at once), then, in Live,
        the file name of the last set Live's log shows loaded. Empty when neither is known.
        Reads files and windows: never call it from the audio thread. */
    juce::String currentSetName(bool hostIsLive);

    /** folder/base, with _2, _3 ... appended until none of base.wav, base.mp4 and base.log
        (or an older base.txt) exist and the name differs from `previous`. Two takes in the same second must not
        share a name, or the second would overwrite the first. */
    juce::File uniqueBase(const juce::File& folder, const juce::String& base, const juce::File& previous);

    /** Default output folder when none is chosen: Videos/DawCam. */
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

    /** The .als file of the last set loaded in a given log text, or an invalid File for none or a template. */
    juce::File liveSetFromLog(const juce::String& logText);

    /** The .als file of the set Live has open, from its log, or an invalid File. Reads files. */
    juce::File liveSet();

    /** Subfolder of the set folder that takes go to. */
    inline const char* const takesSubfolder = "DawCam";
}
