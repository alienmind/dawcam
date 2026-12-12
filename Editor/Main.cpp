// DawCam Editor: a small app next to the plugin that finishes a take without an editing program.
// Titles at the start and end, a picture, fades, and the sound swapped for a better recording.
// It runs in its own process so decoding and rendering never touch the DAW (CLAUDE.md, rule 4).
#include <juce_gui_basics/juce_gui_basics.h>

#include "EditorComponent.h"

class EditorWindow : public juce::DocumentWindow
{
public:
    EditorWindow() : juce::DocumentWindow("DawCam Editor", juce::Colour(0xff17181c), juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor = new EditorComponent(), true);
        setResizable(true, true);
        setResizeLimits(900, 640, 10000, 10000);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    EditorComponent* editor = nullptr;
};

class EditorApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "DawCam Editor"; }
    const juce::String getApplicationVersion() override { return DAWCAM_VERSION; }
    // One window: the plugin's Edit button sends the next take to the one already open.
    bool moreThanOneInstanceAllowed() override { return false; }

    void initialise(const juce::String& commandLine) override
    {
        lookAndFeel.setColourScheme(juce::LookAndFeel_V4::getMidnightColourScheme());
        juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
        window = std::make_unique<EditorWindow>();
        openFrom(commandLine);
    }

    void shutdown() override
    {
        window.reset();
        juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        openFrom(commandLine);
        if (window != nullptr)
            window->toFront(true);
    }

private:
    void openFrom(const juce::String& commandLine)
    {
        const auto path = commandLine.trim().unquoted();
        const juce::File file = juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File();
        if (window != nullptr && file.existsAsFile())
            window->editor->openTake(file);
    }

    juce::LookAndFeel_V4 lookAndFeel;
    std::unique_ptr<EditorWindow> window;
};

START_JUCE_APPLICATION(EditorApplication)
