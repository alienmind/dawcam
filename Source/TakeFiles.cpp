#include "TakeFiles.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace TakeFiles
{
    juce::String baseNameFor(juce::Time time, const juce::String& setName)
    {
        auto name = juce::File::createLegalFileName(setName.trim()).substring(0, 60).trim();
        while (name.endsWithChar('.'))   // Windows drops a trailing dot from a file name
            name = name.dropLastCharacters(1).trim();
        return (name.isEmpty() ? juce::String("dawcam") : name) + "_" + time.formatted("%Y%m%d_%H%M%S");
    }

    juce::String setNameFromWindowTitle(const juce::String& title)
    {
        // Hosts put the project and their own name in the title, split by " - ", in either order:
        // "Piano* - Ableton Live 12 Suite" (seen), "Name [path] - REAPER v7.x", "Cubase Pro Project - Name".
        static const char* const hosts[] = { "Ableton Live", "REAPER", "FL Studio", "Cubase", "Nuendo",
                                             "Bitwig Studio", "Studio One", "Reason", "Cakewalk" };
        // StringArray::fromTokens would split on each of ' ', '-' and ' ': split on the whole separator.
        juce::StringArray parts;
        for (auto rest = title;;)
        {
            const auto at = rest.indexOf(" - ");
            parts.add(at < 0 ? rest : rest.substring(0, at));
            if (at < 0)
                break;
            rest = rest.substring(at + 3);
        }
        bool sawHost = false;
        for (int i = parts.size(); --i >= 0;)
        {
            for (auto* host : hosts)
            {
                if (parts[i].containsIgnoreCase(host))
                {
                    parts.remove(i);
                    sawHost = true;
                    break;
                }
            }
        }
        if (! sawHost)
            return {};   // not a host window we know: better no name than a wrong one

        auto name = parts.joinIntoString(" - ");
        // A path or state in brackets ("[C:\...\Name.rpp]", "[modified]"), and the unsaved-changes star.
        for (int open; (open = name.lastIndexOfChar('[')) >= 0;)
        {
            const auto close = name.indexOfChar(open, ']');
            name = name.substring(0, open) + (close > open ? name.substring(close + 1) : juce::String());
        }
        name = name.removeCharacters("*").trim();

        if (name.isEmpty() || name.startsWithIgnoreCase("Untitled"))
            return {};
        return name;
    }

    juce::String hostWindowTitle()
    {
       #if JUCE_WINDOWS
        struct Search { DWORD pid; juce::String title; } search { GetCurrentProcessId(), {} };
        EnumWindows([](HWND hwnd, LPARAM param) -> BOOL
        {
            auto& s = *reinterpret_cast<Search*>(param);
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            // The host's main window: ours, visible and not owned. Plugin windows are owned or children.
            if (pid != s.pid || ! IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER) != nullptr)
                return TRUE;
            // GetWindowText would send WM_GETTEXT to the message thread and wait for it; this reads
            // the title the window already stores, so the Recorder thread can never block on the UI.
            WCHAR buffer[512] = {};
            if (InternalGetWindowText(hwnd, buffer, 512) <= 0)
                return TRUE;
            const juce::String text(buffer);
            const bool namesSet = setNameFromWindowTitle(text).isNotEmpty();
            if (namesSet || s.title.isEmpty())
                s.title = text;
            return namesSet ? FALSE : TRUE;   // stop at the first window that names a set
        }, reinterpret_cast<LPARAM>(&search));
        return search.title;
       #else
        return {};
       #endif
    }

    juce::String currentSetName(bool hostIsLive)
    {
        const auto fromTitle = setNameFromWindowTitle(hostWindowTitle());
        if (fromTitle.isNotEmpty())
            return fromTitle;
        if (hostIsLive)
            return liveSet().getFileNameWithoutExtension();
        return {};
    }

    juce::File uniqueBase(const juce::File& folder, const juce::String& base, const juce::File& previous)
    {
        auto isFree = [&](const juce::File& candidate)
        {
            return candidate != previous
                && ! candidate.withFileExtension("wav").exists()
                && ! candidate.withFileExtension("mp4").exists()
                && ! videoOnlyFile(candidate).exists()
                && ! candidate.withFileExtension("log").exists()
                && ! candidate.withFileExtension("txt").exists();   // takes from before the rename
        };

        auto candidate = folder.getChildFile(base);
        for (int n = 2; ! isFree(candidate); ++n)
            candidate = folder.getChildFile(base + "_" + juce::String(n));

        return candidate;
    }

    juce::File defaultFolder()
    {
        return juce::File::getSpecialLocation(juce::File::userMoviesDirectory).getChildFile("DawCam");
    }

    juce::File videoOnlyFile(const juce::File& base)
    {
        return base.getSiblingFile(base.getFileName() + "_video.mp4");
    }

    juce::File liveSetFolderFromLog(const juce::String& logText)
    {
        const auto set = liveSetFromLog(logText);
        return set == juce::File() ? juce::File() : set.getParentDirectory();
    }

    juce::File liveSetFromLog(const juce::String& logText)
    {
        const juce::String marker = "Loading document \"";
        const auto at = logText.lastIndexOf(marker);
        if (at < 0)
            return {};

        const auto start = at + marker.length();
        const auto end = logText.indexOfChar(start, '"');
        if (end <= start)
            return {};

        const auto path = logText.substring(start, end);
        if (! juce::File::isAbsolutePath(path))
            return {};

        const juce::File set(path);

        // A new set is loaded from a template: there is no project folder yet.
        const auto lower = path.toLowerCase().replaceCharacter('/', '\\');
        if (lower.contains("\\resources\\builtin\\")
            || set.getParentDirectory().getFileName().equalsIgnoreCase("Templates")
            || set.getFileName().equalsIgnoreCase("DefaultLiveSet.als")
            || lower.contains("\\ableton\\live reports\\")
            || lower.contains("\\preferences\\crash\\"))
            return {};

        return set;
    }

    juce::File liveSetFolder()
    {
        const auto set = liveSet();
        const auto folder = set == juce::File() ? juce::File() : set.getParentDirectory();
        return folder.isDirectory() ? folder : juce::File();
    }

    juce::File liveSet()
    {
        // %APPDATA%/Ableton/Live <version>/Preferences/Log.txt, the newest one is the running Live.
        const auto ableton = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Ableton");
        juce::File newest;
        for (const auto& entry : juce::RangedDirectoryIterator(ableton, false, "Live *", juce::File::findDirectories))
        {
            const auto log = entry.getFile().getChildFile("Preferences").getChildFile("Log.txt");
            if (log.existsAsFile() && (newest == juce::File() || log.getLastModificationTime() > newest.getLastModificationTime()))
                newest = log;
        }

        if (newest == juce::File())
            return {};

        // The log grows to a few MB; the last load is near the end.
        juce::FileInputStream in(newest);
        if (! in.openedOk())
            return {};

        const juce::int64 tail = 4 * 1024 * 1024;
        in.setPosition(juce::jmax<juce::int64>(0, in.getTotalLength() - tail));
        juce::MemoryBlock data;
        in.readIntoMemoryBlock(data);

        return liveSetFromLog(juce::String::fromUTF8((const char*) data.getData(), (int) data.getSize()));
    }
}
