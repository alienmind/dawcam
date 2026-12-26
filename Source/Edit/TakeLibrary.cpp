#include "TakeLibrary.h"

namespace TakeLibrary
{
    namespace
    {
        bool isEditName(const juce::String& base)
        {
            if (base.endsWith("_edit"))
                return true;
            const auto tail = base.fromLastOccurrenceOf("_edit_", false, false);
            return base.contains("_edit_") && tail.isNotEmpty() && tail.containsOnly("0123456789");
        }

        juce::String inUseHint()
        {
            return " (is it open in the Edit tab or in another program?)";
        }
    }

    juce::Array<Entry> scan(const juce::File& folder)
    {
        juce::Array<Entry> list;
        for (const auto& f : folder.findChildFiles(juce::File::findFiles, false, "*.mp4"))
        {
            const auto base = f.getFileNameWithoutExtension();
            if (base.endsWith("_video"))
                continue;
            Entry e;
            e.mp4 = f;
            e.bytes = f.getSize();
            e.modified = f.getLastModificationTime();
            e.hasWav = f.withFileExtension("wav").existsAsFile();
            e.isEdit = isEditName(base);
            list.add(e);
        }
        std::sort(list.begin(), list.end(), [](const Entry& a, const Entry& b) { return a.modified > b.modified; });
        return list;
    }

    juce::Array<juce::File> filesOf(const juce::File& mp4)
    {
        juce::Array<juce::File> files { mp4 };
        for (auto* ext : { "wav", "log" })
            if (mp4.withFileExtension(ext).existsAsFile())
                files.add(mp4.withFileExtension(ext));
        return files;
    }

    juce::File audioOutputFor(const juce::File& mp4)
    {
        auto out = mp4.withFileExtension("wav");
        const auto base = mp4.getFileNameWithoutExtension();
        for (int n = 1; out.exists(); ++n)
            out = mp4.getSiblingFile(base + (n == 1 ? juce::String("_audio") : "_audio_" + juce::String(n)) + ".wav");
        return out;
    }

    juce::String rename(const juce::File& mp4, const juce::String& newBase, juce::File& renamed)
    {
        const auto name = newBase.trim();
        if (name.isEmpty())
            return "the name is empty";
        if (juce::File::createLegalFileName(name) != name)
            return "a name cannot hold \\ / : * ? \" < > |";
        if (name == mp4.getFileNameWithoutExtension())
        {
            renamed = mp4;
            return {};
        }

        const auto from = filesOf(mp4);
        juce::Array<juce::File> to;
        for (const auto& f : from)
        {
            const auto target = f.getSiblingFile(name + f.getFileExtension());
            if (target.exists())
                return target.getFileName() + " already exists";
            to.add(target);
        }

        for (int i = 0; i < from.size(); ++i)
        {
            if (! from[i].moveFileTo(to[i]))
            {
                // Put back what already moved, so the take stays together.
                for (int j = 0; j < i; ++j)
                    to[j].moveFileTo(from[j]);
                return "cannot rename " + from[i].getFileName() + inUseHint();
            }
        }
        renamed = to[0];
        return {};
    }

    juce::String moveToTrash(const juce::File& mp4)
    {
        for (const auto& f : filesOf(mp4))
            if (! f.moveToTrash())
                return "cannot move " + f.getFileName() + " to the Recycle Bin" + inUseHint();
        return {};
    }
}
