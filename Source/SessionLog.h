#pragma once

#include <juce_core/juce_core.h>

/**
    A plain text log of what DawCam did, in <user app data>/DawCam/session.log, so the lines
    before a crash or a blue screen survive it.

    Each line is written and flushed to the disk (FlushFileBuffers) at once, so it costs a disk
    write: log events (an editor opening, a take starting), never per block or per frame.
    Never call it from the audio thread: it locks and does file I/O.

    Every process that loads DawCam writes to the same file. Each line carries a short session
    id, so lines from two processes can be told apart.
*/
namespace SessionLog
{
    /** Appends one line. Message, control, camera and mux threads. */
    void write(const juce::String& event);

    /** A plugin instance was created or destroyed. The first one writes the session's header
        and notes earlier sessions that never wrote their end line (a crash, or a kill). */
    void instanceCreated();
    void instanceDestroyed();

    juce::File file();
}
