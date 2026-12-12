#include "SessionLog.h"

namespace
{
    // Past this size the log moves to session.old.log when a session starts.
    constexpr juce::int64 maxBytes = 1024 * 1024;
    // How far back a new session looks for sessions that did not end.
    constexpr juce::int64 tailBytes = 256 * 1024;

    juce::CriticalSection& lock()
    {
        static juce::CriticalSection l;
        return l;
    }

    const juce::String& sessionId()
    {
        static const juce::String id = juce::String::toHexString(juce::Random::getSystemRandom().nextInt()).paddedLeft('0', 8);
        return id;
    }

    int instances = 0;     // guarded by lock()
    bool started = false;  // guarded by lock()

    void appendLine(const juce::String& text)
    {
        const auto f = SessionLog::file();
        f.getParentDirectory().createDirectory();

        juce::FileOutputStream out(f);
        if (! out.openedOk())
            return;

        const auto line = juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S.")
                        + juce::String(juce::Time::getCurrentTime().getMilliseconds()).paddedLeft('0', 3)
                        + " [" + sessionId() + "] " + text + "\r\n";
        out.writeText(line, false, false, nullptr);
        out.flush();   // FileOutputStream::flush calls FlushFileBuffers on Windows
    }

    /** Session ids in the log's tail with a start line but no end line. */
    juce::StringArray unfinishedSessions()
    {
        const auto f = SessionLog::file();
        juce::FileInputStream in(f);
        if (! in.openedOk())
            return {};

        in.setPosition(juce::jmax((juce::int64) 0, in.getTotalLength() - tailBytes));
        juce::StringArray lines;
        lines.addLines(in.readEntireStreamAsString());

        juce::StringArray open;
        for (const auto& l : lines)
        {
            const auto id = l.fromFirstOccurrenceOf("[", false, false).upToFirstOccurrenceOf("]", false, false);
            if (id.length() != 8)
                continue;
            if (l.contains("] session start"))
                open.addIfNotAlreadyThere(id);
            else if (l.contains("] session end"))
                open.removeString(id);
        }
        return open;
    }

    void startSession()
    {
        const auto f = SessionLog::file();
        const auto previous = unfinishedSessions();

        if (f.getSize() > maxBytes)
            f.moveFileTo(f.getSiblingFile("session.old.log"));

        appendLine("session start: DawCam " DAWCAM_VERSION " in "
                   + juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFileName()
                   + ", " + juce::SystemStats::getOperatingSystemName());

        for (const auto& id : previous)
            appendLine("note: session " + id + " has no end line (still running in another process, killed, or the machine crashed)");
    }
}

namespace SessionLog
{
    juce::File file()
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("DawCam").getChildFile("session.log");
    }

    void write(const juce::String& event)
    {
        const juce::ScopedLock sl(lock());
        if (! started)
        {
            started = true;
            startSession();
        }
        appendLine(event);
    }

    void instanceCreated()
    {
        const juce::ScopedLock sl(lock());
        write("plugin instance created (" + juce::String(++instances) + " open)");
    }

    void instanceDestroyed()
    {
        const juce::ScopedLock sl(lock());
        write("plugin instance destroyed (" + juce::String(--instances) + " open)");
        if (instances == 0)
        {
            appendLine("session end");
            started = false;
        }
    }
}
