#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "Theme.h"

/** A small button drawn from a path, with an optional word next to it. */
class IconButton : public juce::Button
{
public:
    using Painter = std::function<void(juce::Graphics&, juce::Rectangle<float>)>;

    IconButton(const juce::String& name, Painter p) : juce::Button(name), painter(std::move(p)) {}

    void setCaption(const juce::String& c) { if (c != caption) { caption = c; repaint(); } }
    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    Painter painter;
    juce::String caption;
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
    juce::Image logo;
    juce::Rectangle<int> logoArea, textArea;
    juce::HyperlinkButton link { "github.com/alienmind/dawcam", juce::URL("https://github.com/alienmind/dawcam") };
    IconButton closeButton;
};

/** Overlay with the plugin's settings. Reads and writes them on the processor. */
class SettingsPanel : public juce::Component
{
public:
    explicit SettingsPanel(DawCamAudioProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;

    /** Loads the current values into the controls. */
    void refresh();

    std::function<void()> onClose;

private:
    void apply();

    DawCamAudioProcessor& processor;
    juce::ToggleButton saveMp4 { "Save the MP4 (video + audio)" };
    juce::ToggleButton keepLossless { "Keep the lossless audio (WAV + log)" };
    juce::ToggleButton recordInBackground { "AutoRec with the window closed" };
    juce::ToggleButton openInEditor { "Open each take in DawCam Editor" };
    juce::Label qualityLabel { {}, "Video quality" }, audioLabel { {}, "MP4 audio" };
    juce::ComboBox quality, mp4Audio;
    IconButton closeButton;
    juce::Rectangle<int> card, takeTitle, automaticTitle;
};

class DawCamAudioProcessorEditor : public juce::AudioProcessorEditor,
                                    private juce::Timer
{
public:
    explicit DawCamAudioProcessorEditor(DawCamAudioProcessor&);
    ~DawCamAudioProcessorEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    void timerCallback() override;
    void chooseFolder();
    void launchFolderChooser();
    void showCameraMenu();
    void nextCamera();
    void openEditor(const juce::File& take);
    juce::String statusText(const Recorder::Status&) const;
    juce::String hintText(const Recorder::Status&) const;

    // Before every component, so it is destroyed after them.
    ui::Look look;

    DawCamAudioProcessor& processor;

    juce::Image preview;
    int previewSerial = -1;
    juce::String cameraError, cameraName;
    Recorder::Status status;

    juce::Rectangle<int> logoArea, pictureArea, statusArea, autoRecArea;

    juce::Label cameraLabel;
    IconButton switchButton, folderButton, editButton, settingsButton, aboutButton;
    juce::File lastOpenedInEditor;   // so Settings > Open each take opens each one once
    juce::ToggleButton autoRecToggle { "AutoRec" };
    juce::ComboBox followBox;
    RecButton recButton;
    AboutPanel about;
    SettingsPanel settings;

    // Made after the controls are set up: a ComboBoxAttachment needs the items in place.
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> recAttachment, autoRecAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> followAttachment;

    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DawCamAudioProcessorEditor)
};
