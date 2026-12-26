#include "TakesComponent.h"

#include "Edit/MediaIO.h"
#include "Theme.h"

namespace
{
    const juce::String folderKey { "takesFolder" };

    class Job : public juce::Thread
    {
    public:
        Job(const juce::String& name, std::function<void(Job&)> work) : juce::Thread(name), fn(std::move(work)) {}
        void run() override { fn(*this); }

    private:
        std::function<void(Job&)> fn;
    };

    juce::String clock(double seconds)
    {
        if (seconds <= 0.0)
            return "-";
        const auto s = juce::roundToInt(seconds);
        return s >= 3600 ? juce::String::formatted("%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60)
                         : juce::String::formatted("%d:%02d", s / 60, s % 60);
    }

    juce::String megabytes(juce::int64 bytes)
    {
        return juce::String((double) bytes / (1024.0 * 1024.0), 1) + " MB";
    }
}

TakesComponent::TakesComponent(const juce::File& settingsFile)
{
    juce::PropertiesFile::Options options;
    options.applicationName = "DawCam Editor";
    options.filenameSuffix = ".settings";
    options.folderName = "DawCam";
    options.osxLibrarySubFolder = "Application Support";
    properties = settingsFile == juce::File() ? std::make_unique<juce::PropertiesFile>(options)
                                              : std::make_unique<juce::PropertiesFile>(settingsFile, options);

    addAndMakeVisible(folderButton);
    folderButton.onClick = [this] { chooseFolder(); };
    addAndMakeVisible(folderLabel);
    folderLabel.setFont(ui::font(12.5f));
    folderLabel.setColour(juce::Label::textColourId, ui::dim);
    folderLabel.setMinimumHorizontalScale(0.6f);
    addAndMakeVisible(refreshButton);
    refreshButton.onClick = [this] { refresh(); };

    addAndMakeVisible(table);
    auto& header = table.getHeader();
    header.addColumn("Take", name, 420, 120, 2000, juce::TableHeaderComponent::notSortable);
    header.addColumn("Length", length, 80, 60, 140, juce::TableHeaderComponent::notSortable);
    header.addColumn("Size", size, 90, 60, 140, juce::TableHeaderComponent::notSortable);
    header.addColumn("Saved", date, 150, 100, 240, juce::TableHeaderComponent::notSortable);
    header.addColumn("WAV kept", wav, 90, 60, 140, juce::TableHeaderComponent::notSortable);
    header.setStretchToFitActive(true);
    table.setRowHeight(32);
    table.setHeaderHeight(30);

    for (auto* b : { &editButton, &extractButton, &renameButton, &showButton, &trashButton })
        addAndMakeVisible(*b);
    editButton.setTooltip("Open the take in the Edit tab");
    extractButton.setTooltip("Save the MP4's sound as a WAV next to it. For takes saved without "
                             "\"Keep the lossless audio\": the WAV is the decoded AAC, not the original.");
    trashButton.setTooltip("The MP4 and, when they are there, its WAV and .log");
    editButton.onClick = [this] { if (onEdit != nullptr && selected().existsAsFile()) onEdit(selected()); };
    extractButton.onClick = [this]
    {
        if (extracting.load())
            abortExtract = true;
        else
            extractAudio();
    };
    renameButton.onClick = [this] { renameSelected(); };
    showButton.onClick = [this]
    {
        if (lastExtracted.existsAsFile())
            lastExtracted.revealToUser();
        else if (selected().existsAsFile())
            selected().revealToUser();
    };
    trashButton.onClick = [this] { trashSelected(); };

    addAndMakeVisible(progress);
    progress.setPercentageDisplay(true);
    addAndMakeVisible(status);
    status.setFont(ui::font(12.5f));
    status.setJustificationType(juce::Justification::centredLeft);

    auto saved = juce::File(properties->getValue(folderKey));
    if (! saved.isDirectory())
        saved = juce::File::getSpecialLocation(juce::File::userMoviesDirectory).getChildFile("DawCam");
    setFolder(saved);
    startTimerHz(10);
}

TakesComponent::~TakesComponent()
{
    stopTimer();
    abortExtract = true;
    stopWorkers();
    if (extractWorker != nullptr)
        extractWorker->stopThread(30000);
}

void TakesComponent::stopWorkers()
{
    if (durationWorker != nullptr)
        durationWorker->stopThread(5000);
    durationWorker.reset();
}

void TakesComponent::showTake(const juce::File& mp4)
{
    const auto listed = [&]
    {
        for (const auto& e : entries)
            if (e.mp4 == mp4)
                return true;
        return false;
    };
    if (mp4.getParentDirectory() != folder)
        setFolder(mp4.getParentDirectory());
    else if (! listed())
        refresh();
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].mp4 == mp4)
            table.selectRow(i);
}

void TakesComponent::setFolder(const juce::File& f)
{
    folder = f;
    properties->setValue(folderKey, f.getFullPathName());
    properties->saveIfNeeded();
    folderLabel.setText(f.getFullPathName(), juce::dontSendNotification);
    refresh();
}

void TakesComponent::refresh()
{
    const auto keep = selected();
    stopWorkers();
    entries = folder.isDirectory() ? TakeLibrary::scan(folder) : juce::Array<TakeLibrary::Entry>();
    table.updateContent();
    table.deselectAllRows();
    for (int i = 0; i < entries.size(); ++i)
        if (entries[i].mp4 == keep)
            table.selectRow(i);
    table.repaint();
    if (! extracting.load())
        setStatus(! folder.isDirectory() ? folder.getFullPathName() + " does not exist"
                  : entries.isEmpty()    ? "No MP4 in this folder. Folder... picks another"
                                         : juce::String(entries.size()) + (entries.size() == 1 ? " take" : " takes"));
    updateButtons();

    // Lengths need each file opened: done off the message thread, one by one.
    juce::Array<juce::File> todo;
    for (const auto& e : entries)
        if (durations.find(e.mp4.getFullPathName()) == durations.end())
            todo.add(e.mp4);
    if (todo.isEmpty())
        return;

    juce::Component::SafePointer<TakesComponent> safe(this);
    durationWorker = std::make_unique<Job>("DawCam takes lengths", [safe, todo](Job& job)
    {
        for (const auto& f : todo)
        {
            if (job.threadShouldExit())
                return;
            MediaIO::VideoReader reader;
            const auto seconds = reader.open(f).isEmpty() ? reader.getDurationSeconds() : 0.0;
            juce::MessageManager::callAsync([safe, f, seconds]
            {
                if (safe == nullptr)
                    return;
                safe->durations[f.getFullPathName()] = seconds;
                safe->table.repaint();
            });
        }
    });
    durationWorker->startThread();
}

void TakesComponent::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser>("Choose a folder of takes", folder);
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [this](const juce::FileChooser& fc)
                         {
                             if (fc.getResult().isDirectory())
                                 setFolder(fc.getResult());
                         });
}

juce::File TakesComponent::selected() const
{
    const auto row = table.getSelectedRow();
    return juce::isPositiveAndBelow(row, entries.size()) ? entries[row].mp4 : juce::File();
}

void TakesComponent::updateButtons()
{
    const bool any = selected().existsAsFile();
    const bool idle = ! extracting.load();
    editButton.setEnabled(any && idle);
    extractButton.setEnabled(any || ! idle);
    extractButton.setButtonText(idle ? "Extract audio" : "Stop");
    renameButton.setEnabled(any && idle);
    showButton.setEnabled(any || lastExtracted.existsAsFile());
    trashButton.setEnabled(any && idle);
    folderButton.setEnabled(idle);
}

void TakesComponent::setStatus(const juce::String& text, bool isError)
{
    status.setText(text, juce::dontSendNotification);
    status.setColour(juce::Label::textColourId, isError ? ui::amber : ui::text);
}

void TakesComponent::extractAudio()
{
    const auto mp4 = selected();
    if (! mp4.existsAsFile() || extracting.load())
        return;

    const auto out = TakeLibrary::audioOutputFor(mp4);
    extracting = true;
    abortExtract = false;
    extractProgress = 0.0;
    lastExtracted = {};
    setStatus("Extracting the audio to " + out.getFileName() + "...");
    updateButtons();

    juce::Component::SafePointer<TakesComponent> safe(this);
    if (extractWorker != nullptr)
        extractWorker->stopThread(1000);
    extractWorker = std::make_unique<Job>("DawCam extract audio", [safe, mp4, out, this](Job&)
    {
        const auto error = MediaIO::extractAudio(mp4, out, [this](double p) { extractProgress = p; },
                                                 [this] { return abortExtract.load(); });
        juce::MessageManager::callAsync([safe, out, error]
        {
            if (safe == nullptr)
                return;
            auto& self = *safe;
            self.extracting = false;
            self.refresh();   // first: it writes the number of takes in the status and forgets the extracted file
            if (error.isEmpty())
            {
                self.lastExtracted = out;
                self.progressValue = 1.0;
                self.setStatus("Saved " + out.getFileName() + " (" + megabytes(out.getSize()) + ")");
            }
            else
            {
                self.progressValue = 0.0;
                self.setStatus("Audio not extracted: " + error, error != "stopped");
            }
            self.updateButtons();
        });
    });
    extractWorker->startThread();
}

void TakesComponent::renameSelected()
{
    const auto mp4 = selected();
    if (! mp4.existsAsFile())
        return;

    auto* box = new juce::AlertWindow("Rename the take", "The WAV and .log of the take are renamed with it.",
                                      juce::MessageBoxIconType::NoIcon, this);
    box->addTextEditor("name", mp4.getFileNameWithoutExtension(), "New name");
    box->getTextEditor("name")->setIndents(8, 2);
    box->addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    box->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<TakesComponent> safe(this);
    juce::Component::SafePointer<juce::AlertWindow> safeBox(box);
    box->enterModalState(true, juce::ModalCallbackFunction::create([safe, safeBox, mp4](int result)
    {
        if (safe == nullptr || safeBox == nullptr || result != 1)
            return;
        juce::File renamed;
        const auto error = TakeLibrary::rename(mp4, safeBox->getTextEditorContents("name"), renamed);
        if (error.isNotEmpty())
        {
            safe->setStatus("Not renamed: " + error, true);
            return;
        }
        safe->durations.erase(mp4.getFullPathName());
        safe->showTake(renamed);
        safe->setStatus("Renamed to " + renamed.getFileName());
    }), true);
}

void TakesComponent::trashSelected()
{
    const auto mp4 = selected();
    if (! mp4.existsAsFile())
        return;

    juce::StringArray names;
    for (const auto& f : TakeLibrary::filesOf(mp4))
        names.add(f.getFileName());

    auto* box = new juce::AlertWindow("Move to the Recycle Bin?", names.joinIntoString("\n"),
                                      juce::MessageBoxIconType::QuestionIcon, this);
    box->addButton("Move to Recycle Bin", 1);
    box->addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));

    juce::Component::SafePointer<TakesComponent> safe(this);
    box->enterModalState(true, juce::ModalCallbackFunction::create([safe, mp4](int result)
    {
        if (safe == nullptr || result != 1)
            return;
        const auto error = TakeLibrary::moveToTrash(mp4);
        safe->refresh();
        safe->setStatus(error.isEmpty() ? "Moved " + mp4.getFileName() + " to the Recycle Bin" : error, error.isNotEmpty());
    }), true);
}

void TakesComponent::timerCallback()
{
    if (extracting.load())
        progressValue = extractProgress.load();
}

int TakesComponent::getNumRows()
{
    return entries.size();
}

void TakesComponent::paintRowBackground(juce::Graphics& g, int, int w, int h, bool isSelected)
{
    if (isSelected)
    {
        g.fillAll(ui::cyan.withAlpha(0.1f));
        g.setColour(ui::cyan);
        g.fillRoundedRectangle(1.0f, 6.0f, 3.0f, (float) h - 12.0f, 1.5f);
    }
    g.setColour(ui::lineColour);
    g.fillRect(0, h - 1, w, 1);
}

void TakesComponent::paintCell(juce::Graphics& g, int row, int column, int w, int h, bool isSelected)
{
    if (! juce::isPositiveAndBelow(row, entries.size()))
        return;
    const auto& e = entries.getReference(row);

    juce::String text;
    switch (column)
    {
        case name:   text = e.mp4.getFileName() + (e.isEdit ? "  (edited)" : ""); break;
        case length:
        {
            const auto it = durations.find(e.mp4.getFullPathName());
            text = it != durations.end() ? clock(it->second) : "...";
            break;
        }
        case size:   text = megabytes(e.bytes); break;
        case date:   text = e.modified.formatted("%Y-%m-%d %H:%M"); break;
        case wav:    text = e.hasWav ? "yes" : "-"; break;
        default:     break;
    }
    g.setColour(column == name || isSelected ? ui::text : ui::dim);
    g.setFont(ui::font(13.0f, column == name && isSelected ? ui::Weight::semiBold : ui::Weight::regular));
    g.drawText(text, 12, 0, w - 16, h, juce::Justification::centredLeft, true);
}

void TakesComponent::cellDoubleClicked(int row, int, const juce::MouseEvent&)
{
    if (juce::isPositiveAndBelow(row, entries.size()) && onEdit != nullptr && ! extracting.load())
        onEdit(entries[row].mp4);
}

void TakesComponent::returnKeyPressed(int row)
{
    if (juce::isPositiveAndBelow(row, entries.size()) && onEdit != nullptr && ! extracting.load())
        onEdit(entries[row].mp4);
}

void TakesComponent::deleteKeyPressed(int)
{
    if (! extracting.load())
        trashSelected();
}

void TakesComponent::selectedRowsChanged(int)
{
    lastExtracted = {};
    updateButtons();
}

void TakesComponent::visibilityChanged()
{
    // A render in the Edit tab may have added a file.
    if (isShowing() && ! extracting.load())
        refresh();
}

void TakesComponent::paint(juce::Graphics& g)
{
    g.fillAll(ui::background);
    ui::drawCard(g, tableCard.toFloat());
}

void TakesComponent::resized()
{
    auto area = getLocalBounds().reduced(12, 0).withTrimmedBottom(10);

    auto top = area.removeFromTop(32);
    folderButton.setBounds(top.removeFromLeft(110));
    refreshButton.setBounds(top.removeFromRight(100));
    folderLabel.setBounds(top.reduced(8, 0));
    area.removeFromTop(8);

    auto bottom = area.removeFromBottom(24);
    status.setBounds(bottom.removeFromLeft(bottom.getWidth() - 220));
    progress.setBounds(bottom.removeFromRight(210).reduced(0, 2));
    area.removeFromBottom(8);

    auto buttons = area.removeFromBottom(32);
    for (auto* b : { &editButton, &extractButton, &renameButton, &showButton })
    {
        b->setBounds(buttons.removeFromLeft(150));
        buttons.removeFromLeft(8);
    }
    trashButton.setBounds(buttons.removeFromRight(180));
    area.removeFromBottom(8);

    tableCard = area;
    table.setBounds(area.reduced(6, 4));
}
