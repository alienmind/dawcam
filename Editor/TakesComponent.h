#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Edit/TakeLibrary.h"

/** The Takes tab: the MP4s of a folder, and what can be done to one without editing it. */
class TakesComponent : public juce::Component,
                       private juce::TableListBoxModel,
                       private juce::Timer
{
public:
    /** settingsFile is where the last folder is remembered: the user's own file when none is given. */
    explicit TakesComponent(const juce::File& settingsFile = {});
    ~TakesComponent() override;

    /** Shows the folder a take is in, and selects it. */
    void showTake(const juce::File& mp4);

    /** Called with a take to open in the Edit tab. */
    std::function<void(const juce::File&)> onEdit;

    void paint(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;

private:
    enum Column { name = 1, length, size, date, wav };

    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell(juce::Graphics&, int row, int column, int w, int h, bool selected) override;
    void cellDoubleClicked(int row, int column, const juce::MouseEvent&) override;
    void selectedRowsChanged(int lastRowSelected) override;
    void deleteKeyPressed(int lastRowSelected) override;
    void returnKeyPressed(int lastRowSelected) override;
    void timerCallback() override;

    void setFolder(const juce::File& folder);
    void refresh();
    void chooseFolder();
    void extractAudio();
    void renameSelected();
    void trashSelected();
    void updateButtons();
    void setStatus(const juce::String& text, bool isError = false);
    juce::File selected() const;
    void stopWorkers();

    juce::File folder;
    juce::Array<TakeLibrary::Entry> entries;
    std::map<juce::String, double> durations;   // by full path, filled by the durations worker

    juce::TextButton folderButton { "Folder..." };
    juce::Label folderLabel;
    juce::TextButton refreshButton { "Refresh" };
    juce::TableListBox table { "Takes", this };

    juce::TextButton editButton { "Edit" };
    juce::TextButton extractButton { "Extract audio" };
    juce::TextButton renameButton { "Rename..." };
    juce::TextButton showButton { "Show in folder" };
    juce::TextButton trashButton { "Move to Recycle Bin" };
    double progressValue = 0.0;
    juce::ProgressBar progress { progressValue };
    juce::Label status;

    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::PropertiesFile> properties;
    std::unique_ptr<juce::Thread> durationWorker, extractWorker;
    std::atomic<bool> extracting { false }, abortExtract { false };
    std::atomic<double> extractProgress { 0.0 };
    juce::File lastExtracted;
    juce::Rectangle<int> tableCard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TakesComponent)
};
