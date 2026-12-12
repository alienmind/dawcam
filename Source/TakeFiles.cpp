#include "TakeFiles.h"

namespace TakeFiles
{
    juce::String baseNameFor(juce::Time time)
    {
        return "livecam_" + time.formatted("%Y%m%d_%H%M%S");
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
        return juce::File::getSpecialLocation(juce::File::userMoviesDirectory).getChildFile("LiveCam");
    }

    juce::File videoOnlyFile(const juce::File& base)
    {
        return base.getSiblingFile(base.getFileName() + "_video.mp4");
    }

    juce::File liveSetFolderFromLog(const juce::String& logText)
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

        return set.getParentDirectory();
    }

    juce::File liveSetFolder()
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

        const auto folder = liveSetFolderFromLog(juce::String::fromUTF8((const char*) data.getData(), (int) data.getSize()));
        return folder.isDirectory() ? folder : juce::File();
    }
}
