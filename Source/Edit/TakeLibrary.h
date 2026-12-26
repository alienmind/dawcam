#pragma once

#include <juce_core/juce_core.h>

/**
    The files of the takes in a folder, and the few things done to them from the Takes screen.
    A take is its MP4 plus, when kept, `<base>.wav` and `<base>.log`; rename and the Recycle Bin
    move them together. File work only: message thread or a worker, never the plugin.
*/
namespace TakeLibrary
{
    struct Entry
    {
        juce::File mp4;
        juce::int64 bytes = 0;
        juce::Time modified;
        bool hasWav = false;   // `<base>.wav` is there: the take's lossless audio was kept
        bool isEdit = false;   // written by DawCam Editor: `<name>_edit.mp4`, `<name>_edit_2.mp4`...
    };

    /** The MP4s in `folder`, newest first. The camera's `<base>_video.mp4` (a take still being
        muxed, or a failed mux) is left out. */
    juce::Array<Entry> scan(const juce::File& folder);

    /** The MP4 and those of `<base>.wav` and `<base>.log` that exist. */
    juce::Array<juce::File> filesOf(const juce::File& mp4);

    /** Where extracted audio goes: `<base>.wav`, or `<base>_audio.wav`, `<base>_audio_2.wav`... when
        that is taken (a kept WAV is never replaced). */
    juce::File audioOutputFor(const juce::File& mp4);

    /** Renames the MP4 and its WAV and .log to `newBase`. Nothing moves if a name is taken or not
        allowed. `renamed` gets the new MP4. Empty string on success, else why not. */
    juce::String rename(const juce::File& mp4, const juce::String& newBase, juce::File& renamed);

    /** Moves the MP4, its WAV and its .log to the Recycle Bin. Stops at the first that fails.
        Empty string on success, else why not. */
    juce::String moveToTrash(const juce::File& mp4);
}
