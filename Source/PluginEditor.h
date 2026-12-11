#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

/** A small button drawn from a path, for the overlay icons. */
class IconButton : public juce::Button
{
public:
    using Painter = std::function<void(juce::Graphics&, juce::Rectangle<float>)>;

    IconButton(const juce::String& name, Painter p) : juce::Button(name), painter(std::move(p)) {}

    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    Painter painter;
};

/** Manual record toggle. Red while any take is recording. */
class RecButton : public juce::Button
{
public:
    RecButton() : juce::Button("Rec") { setClickingTogglesState(true); }

    void setRecording(bool r) { if (r != recording) { recording = r; repaint(); } }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    bool recording = false;
};

class AboutPanel : public juce::Component
{
public:
    AboutPanel();
    void paint(juce::Graphics&) override;
    void resized() override;

    std::function<void()> onClose;

private:
    juce::HyperlinkButton link { "livecam.alienmind.io", juce::URL("https://livecam.alienmind.io") };
    IconButton closeButton;
};

class LiveCamAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit LiveCamAudioProcessorEditor(LiveCamAudioProcessor&);
    ~LiveCamAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void chooseFolder();
    void launchFolderChooser();
    void showCameraMenu();
    void nextCamera();
    juce::String statusText(const Recorder::Status&) const;

    LiveCamAudioProcessor& processor;

    juce::Image preview;
    int previewSerial = -1;
    juce::String cameraError, cameraName;
    Recorder::Status status;

    juce::Rectangle<int> titleArea, statusArea;

    juce::Label cameraLabel;
    IconButton switchButton, folderButton;
    juce::ToggleButton autoRecToggle { "AutoRec" };
    juce::ComboBox followBox;
    RecButton recButton;
    AboutPanel about;

    // Made after the controls are set up: a ComboBoxAttachment needs the items in place.
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> recAttachment, autoRecAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> followAttachment;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LiveCamAudioProcessorEditor)
};
