// DawCam Editor: a small app next to the plugin that finishes a take without an editing program.
// Titles at the start and end, a picture, fades, and the sound swapped for a better recording.
// It runs in its own process so decoding and rendering never touch the DAW (CLAUDE.md, rule 4).
#include <juce_gui_basics/juce_gui_basics.h>

#include "EditorComponent.h"
#include "TakesComponent.h"
#include "Theme.h"

/** Two tabs: Edit (one take) and Takes (the files of a folder). */
class MainComponent : public juce::TabbedComponent
{
public:
    /** settingsFile: see TakesComponent. */
    explicit MainComponent(const juce::File& settingsFile = {})
        : juce::TabbedComponent(juce::TabbedButtonBar::TabsAtTop), takes(settingsFile)
    {
        addTab("Edit", ui::background, &editor, false);
        addTab("Takes", ui::background, &takes, false);
        // Every way into the Edit tab also points the Takes tab at that take's folder.
        editor.onTakeOpened = [this](const juce::File& file) { takes.showTake(file); };
        takes.onEdit = [this](const juce::File& file)
        {
            editor.openTake(file);
            setCurrentTabIndex(0);
        };
        setOutline(0);
        setTabBarDepth(56);
        setSize(1280, 790);
    }

    // The tabs point at the members: clear them before the members go.
    ~MainComponent() override { clearTabs(); }

    void paint(juce::Graphics& g) override
    {
        g.fillAll(ui::background);
        ui::drawLogo(g, juce::Rectangle<float>(12.0f, 12.0f, 200.0f, 32.0f));
    }

    void resized() override
    {
        juce::TabbedComponent::resized();
        // The tabs next to the logo instead of over the whole width.
        getTabbedButtonBar().setBounds(12 + (int) ui::logoWidth(32.0f) + 24, 10, 208, 36);
    }

    void openTake(const juce::File& file)
    {
        editor.openTake(file);
        setCurrentTabIndex(0);
    }

    EditorComponent editor;
    TakesComponent takes;
};

class EditorWindow : public juce::DocumentWindow
{
public:
    EditorWindow() : juce::DocumentWindow("DawCam Editor", ui::background, juce::DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(main = new MainComponent(), true);
        setResizable(true, true);
        setResizeLimits(900, 640, 10000, 10000);
        // On a small screen the window starts smaller, never past the edges.
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
            centreWithSize(juce::jmin(getWidth(), display->userArea.getWidth() - 20), juce::jmin(getHeight(), display->userArea.getHeight() - 60));
        setVisible(true);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    MainComponent* main = nullptr;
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
            window->main->openTake(file);
    }

    ui::Look lookAndFeel;
    std::unique_ptr<EditorWindow> window;
};

START_JUCE_APPLICATION(EditorApplication)
