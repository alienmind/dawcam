#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "Edit/EditModel.h"
#include "FramePlayer.h"

/** The frame under the overlays: drawn the way the render draws them, dragged to place them. */
class Preview : public juce::Component
{
public:
    Preview(FramePlayer& player, Edit::Settings& settings, juce::Image& overlay);

    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    /** Where the video is drawn inside this component. */
    juce::Rectangle<float> pictureArea() const;

    std::function<void()> onMoved;

private:
    enum class Dragging { none, title, image };

    FramePlayer& player;
    Edit::Settings& settings;
    juce::Image& overlay;
    Dragging dragging = Dragging::none;
    juce::Point<float> grabOffset;
};

/** The whole editor window: preview, transport and the few controls a jam needs. */
class EditorComponent : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::Timer
{
public:
    EditorComponent();
    ~EditorComponent() override;

    void openTake(const juce::File& file);
    /** Called after a take is opened, from any route: Open..., a drop, the plugin, the Takes tab. */
    std::function<void(const juce::File&)> onTakeOpened;

    void paint(juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void frameArrived();
    void updateControls();
    void chooseTake();
    void choosePicture();
    void chooseAudio();
    void findAudioOffset();
    void render();
    void setStatus(const juce::String& text, bool isError = false);
    void layoutPanel(juce::Rectangle<int> area);

    Edit::Settings settings;
    juce::Image overlay;
    juce::File take;
    FramePlayer player;
    Preview preview { player, settings, overlay };

    // Transport
    juce::TextButton playButton { "Play" };
    juce::Slider position { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Label timeLabel;

    // Panel
    juce::TextButton openButton { "Open a take..." };
    juce::Label fileLabel;

    juce::Label titleHeading { {}, "TITLE" };
    juce::ToggleButton titleOn { "Show a title" };
    juce::TextEditor titleText;
    juce::Slider titleSize { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };

    juce::Label pictureHeading { {}, "PICTURE" };
    juce::TextButton pictureButton { "Choose a picture..." };
    juce::TextButton pictureRemove { "Remove" };
    juce::Slider pictureSize { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };

    juce::Label whenHeading { {}, "WHEN" };
    juce::ToggleButton atIntro { "At the start" }, atOutro { "At the end" };
    juce::Slider overlaySeconds { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };

    juce::Label fadeHeading { {}, "FADE FROM AND TO BLACK" };
    juce::Slider fadeIn { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
    juce::Slider fadeOut { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };

    juce::Label soundHeading { {}, "SOUND" };
    juce::Label soundLabel;
    juce::TextButton soundButton { "Use another file..." };
    juce::TextButton soundReset { "Use the take's" };
    juce::Label offsetLabel { {}, "Starts at (s)" };
    juce::Slider offset { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::TextButton alignButton { "Find it" };
    juce::ToggleButton lossless { "Lossless sound (ALAC)" };

    juce::TextButton renderButton { "Render" };
    juce::TextButton showButton { "Show in folder" };
    double progressValue = 0.0;
    juce::ProgressBar progress { progressValue };
    juce::Label status;

    std::unique_ptr<juce::FileChooser> chooser;
    std::atomic<bool> busy { false }, abortWork { false };
    std::unique_ptr<juce::Thread> worker;
    juce::File lastOutput;

    // Drawn by paint, placed by resized.
    std::vector<juce::Rectangle<int>> cards;
    juce::Rectangle<int> titleSizeCaption, pictureSizeCaption;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EditorComponent)
};
