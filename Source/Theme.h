#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** The look of the plugin and of DawCam Editor, after doc/DESIGN.md. Every colour, font and shape
    comes from here.

    Red is writing: a take being recorded, a file being rendered, and the button that starts it.
    Cyan is on, ready or selected. Amber is a problem. Everything else is grey or white. */
namespace ui
{
    const juce::Colour background { 0xff080b10 }, panel { 0xff11151c }, raised { 0xff1b212b }, well { 0xff080b10 };
    const juce::Colour lineColour { 0xff262d38 }, text { 0xffedeef2 }, dim { 0xffa1abb5 }, faint { 0xff5f6975 };
    const juce::Colour cyan { 0xff81e9f6 }, red { 0xfffd444c }, amber { 0xffffb454 };

    constexpr float corner = 8.0f, controlCorner = 6.0f;

    enum class Weight { regular, semiBold, bold };
    /** Inter, with the size in pixels per em. */
    juce::Font font(float size, Weight = Weight::regular);
    /** For the small capitals that name a card. */
    juce::Font titleFont();

    /** The icon and the name, from the left edge of the area. */
    void drawLogo(juce::Graphics&, juce::Rectangle<float>);
    float logoWidth(float height);
    void drawIcon(juce::Graphics&, juce::Rectangle<float>, float opacity = 1.0f);

    void drawCard(juce::Graphics&, juce::Rectangle<float>);
    void drawTitle(juce::Graphics&, const juce::String&, juce::Rectangle<float>);
    /** Darkens the window and draws a card with a title in its top left corner. */
    void drawDialog(juce::Graphics&, juce::Rectangle<int> window, juce::Rectangle<int> card, const juce::String& title);

    /** The viewfinder of the logo: round silver corners with sharp marks in the accent inside. */
    void drawViewfinder(juce::Graphics&, juce::Rectangle<float>, juce::Colour accent);
    /** The same with a dot and a word in place of the top right mark, like LIVE in the logo. */
    void drawViewfinder(juce::Graphics&, juce::Rectangle<float>, juce::Colour accent, const juce::String& tag, float dotAlpha);

    /** Colours for a button that writes a file: Rec and Render. */
    void makeWriteButton(juce::TextButton&);

    class Look : public juce::LookAndFeel_V4
    {
    public:
        Look();

        void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
        juce::Font getTextButtonFont(juce::TextButton&, int height) override;
        void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;

        void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                              const juce::Slider::SliderStyle, juce::Slider&) override;
        juce::Label* createSliderTextBox(juce::Slider&) override;

        void drawComboBox(juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
        juce::Font getComboBoxFont(juce::ComboBox&) override;
        void positionComboBoxText(juce::ComboBox&, juce::Label&) override;

        juce::Font getPopupMenuFont() override;
        void drawPopupMenuBackground(juce::Graphics&, int w, int h) override;

        juce::Rectangle<int> getTooltipBounds(const juce::String&, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
        void drawTooltip(juce::Graphics&, const juce::String&, int w, int h) override;

        void drawTableHeaderBackground(juce::Graphics&, juce::TableHeaderComponent&) override;
        void drawTableHeaderColumn(juce::Graphics&, juce::TableHeaderComponent&, const juce::String& name, int id, int w, int h,
                                   bool over, bool down, int flags) override;
        void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize,
                           bool over, bool down) override;
        int getDefaultScrollbarWidth() override { return 10; }

        void fillTextEditorBackground(juce::Graphics&, int w, int h, juce::TextEditor&) override;
        void drawTextEditorOutline(juce::Graphics&, int w, int h, juce::TextEditor&) override;

        void drawProgressBar(juce::Graphics&, juce::ProgressBar&, int w, int h, double progress, const juce::String& textToShow) override;
        bool isProgressBarOpaque(juce::ProgressBar&) override { return false; }

        int getTabButtonSpaceAroundImage() override { return 0; }
        int getTabButtonOverlap(int) override { return 0; }
        int getTabButtonBestWidth(juce::TabBarButton&, int depth) override;
        void drawTabButton(juce::TabBarButton&, juce::Graphics&, bool over, bool down) override;
        void drawTabbedButtonBarBackground(juce::TabbedButtonBar&, juce::Graphics&) override;
        void drawTabAreaBehindFrontButton(juce::TabbedButtonBar&, juce::Graphics&, int, int) override {}

        void drawAlertBox(juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
        int getAlertWindowButtonHeight() override { return 32; }
        juce::Font getAlertWindowTitleFont() override;
        juce::Font getAlertWindowMessageFont() override;
        juce::Font getAlertWindowFont() override;

    private:
        // Keeps the fonts and the icon loaded while a window is open.
        struct Hold;
        std::shared_ptr<Hold> hold;
    };
}
