#include "Theme.h"
#include "BinaryData.h"

namespace ui
{
    namespace
    {
        struct Assets
        {
            Assets()
            {
                const auto load = [](const void* data, int size) { return juce::Typeface::createSystemTypefaceFor(data, (size_t) size); };
                faces = { load(BinaryData::InterRegular_ttf, BinaryData::InterRegular_ttfSize),
                          load(BinaryData::InterSemiBold_ttf, BinaryData::InterSemiBold_ttfSize),
                          load(BinaryData::InterBold_ttf, BinaryData::InterBold_ttfSize) };
                if (const auto xml = juce::parseXML(juce::String::fromUTF8(BinaryData::dawcam_icon_svg, BinaryData::dawcam_icon_svgSize)))
                    icon = juce::Drawable::createFromSVG(*xml);
            }
            std::array<juce::Typeface::Ptr, 3> faces;
            std::unique_ptr<juce::Drawable> icon;
        };

        constexpr float iconAspect = 608.0f / 456.0f;

        float widthOf(const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth(f, s); }

        /** One line in each corner. `round` 0 gives the sharp inner marks. */
        juce::Path corners(juce::Rectangle<float> r, float length, float round, bool topRight)
        {
            juce::Path p;
            for (const auto right : { false, true })
                for (const auto bottom : { false, true })
                {
                    if (right && ! bottom && ! topRight)
                        continue;
                    const auto x = right ? r.getRight() : r.getX(), y = bottom ? r.getBottom() : r.getY();
                    const auto dx = right ? -1.0f : 1.0f, dy = bottom ? -1.0f : 1.0f;
                    p.startNewSubPath(x, y + dy * length);
                    p.lineTo(x, y + dy * round);
                    p.quadraticTo(x, y, x + dx * round, y);
                    p.lineTo(x + dx * length, y);
                }
            return p;
        }

        juce::TextLayout tooltipLayout(const juce::String& tip)
        {
            juce::AttributedString s;
            s.append(tip, font(12.0f), text);
            juce::TextLayout layout;
            layout.createLayoutWithBalancedLineLengths(s, 340.0f);
            return layout;
        }
    }

    // Shared, not static: it must be gone before JUCE is when a host unloads the plugin.
    struct Look::Hold { juce::SharedResourcePointer<Assets> assets; };

    juce::Font font(float size, Weight weight)
    {
        const juce::SharedResourcePointer<Assets> assets;
        return juce::Font(juce::FontOptions(assets->faces[(size_t) weight]).withPointHeight(size));
    }

    juce::Font titleFont() { return font(10.5f, Weight::semiBold).withExtraKerningFactor(0.08f); }

    void drawIcon(juce::Graphics& g, juce::Rectangle<float> area, float opacity)
    {
        const juce::SharedResourcePointer<Assets> assets;
        if (assets->icon != nullptr)
            assets->icon->drawWithin(g, area, juce::RectanglePlacement::centred, opacity);
    }

    static juce::Font wordmarkFont(float height) { return font(height * 0.64f, Weight::semiBold); }

    float logoWidth(float height)
    {
        return height * iconAspect + height * 0.28f + widthOf(wordmarkFont(height), "DAWCam") + 2.0f;
    }

    void drawLogo(juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto h = area.getHeight();
        drawIcon(g, area.removeFromLeft(h * iconAspect));
        area.removeFromLeft(h * 0.28f);
        const auto f = wordmarkFont(h);
        g.setFont(f);
        g.setColour(red);
        g.drawText("DAW", area, juce::Justification::centredLeft, false);
        g.setColour(text);
        g.drawText("Cam", area.withTrimmedLeft(widthOf(f, "DAW")), juce::Justification::centredLeft, false);
    }

    void drawCard(juce::Graphics& g, juce::Rectangle<float> r)
    {
        g.setColour(panel);
        g.fillRoundedRectangle(r, corner);
        g.setColour(lineColour);
        g.drawRoundedRectangle(r.reduced(0.5f), corner, 1.0f);
    }

    void drawTitle(juce::Graphics& g, const juce::String& title, juce::Rectangle<float> r)
    {
        g.setColour(dim);
        g.setFont(titleFont());
        g.drawText(title.toUpperCase(), r, juce::Justification::centredLeft);
    }

    void drawDialog(juce::Graphics& g, juce::Rectangle<int> window, juce::Rectangle<int> card, const juce::String& title)
    {
        g.setColour(background.withAlpha(0.88f));
        g.fillRect(window);
        drawCard(g, card.toFloat());
        g.setColour(text);
        g.setFont(font(17.0f, Weight::bold));
        g.drawText(title, card.reduced(18, 0).withHeight(44), juce::Justification::centredLeft);
    }

    void drawViewfinder(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent) { drawViewfinder(g, r, accent, {}, 1.0f); }

    void drawViewfinder(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, const juce::String& tag, float dotAlpha)
    {
        const auto size = juce::jlimit(10.0f, 30.0f, juce::jmin(r.getWidth(), r.getHeight()) * 0.1f);
        const auto thick = juce::jmax(2.0f, size * 0.13f), thin = juce::jmax(1.6f, size * 0.08f);
        const auto marks = r.reduced(size * 0.45f);
        const auto outer = corners(r, size, size * 0.42f, true), inner = corners(marks, size * 0.45f, 0.0f, tag.isEmpty());
        const auto stroke = [&g](const juce::Path& p, float width)
        {
            g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };

        // A soft dark edge keeps the lines readable over a bright picture.
        g.setColour(background.withAlpha(0.35f));
        stroke(outer, thick + 2.0f);
        stroke(inner, thin + 2.0f);
        g.setColour(text.withAlpha(0.9f));
        stroke(outer, thick);
        g.setColour(accent);
        stroke(inner, thin);
        if (tag.isEmpty())
            return;

        const auto f = font(12.0f, Weight::bold);
        auto pill = marks.withHeight(22.0f).withLeft(marks.getRight() - widthOf(f, tag) - 32.0f);
        g.setColour(background.withAlpha(0.72f));
        g.fillRoundedRectangle(pill, 11.0f);
        pill.removeFromLeft(9.0f);
        g.setColour(accent.withAlpha(dotAlpha));
        g.fillEllipse(pill.removeFromLeft(8.0f).withSizeKeepingCentre(8.0f, 8.0f));
        g.setColour(accent);
        g.setFont(f);
        g.drawText(tag, pill.withTrimmedLeft(6.0f), juce::Justification::centredLeft, false);
    }

    void makeWriteButton(juce::TextButton& b)
    {
        b.setColour(juce::TextButton::buttonColourId, red);
        b.setColour(juce::TextButton::textColourOffId, background);
    }

    //==============================================================================
    // No setDefaultSansSerifTypeface here: in DawCam Editor this is the app's default look, and the
    // titles drawn into a rendered video take their font from it (Source/Edit/EditModel.cpp).
    Look::Look() : hold(std::make_shared<Hold>())
    {
        const auto clear = juce::Colours::transparentBlack;
        for (const auto& [id, colour] : std::initializer_list<std::pair<int, juce::Colour>> {
                 { juce::ResizableWindow::backgroundColourId, background }, { juce::DocumentWindow::textColourId, text },
                 { juce::TextButton::buttonColourId, raised }, { juce::TextButton::buttonOnColourId, cyan },
                 { juce::TextButton::textColourOnId, background }, { juce::TextButton::textColourOffId, text },
                 { juce::HyperlinkButton::textColourId, cyan },
                 { juce::ComboBox::backgroundColourId, raised }, { juce::ComboBox::textColourId, text },
                 { juce::PopupMenu::backgroundColourId, raised }, { juce::PopupMenu::textColourId, text }, { juce::PopupMenu::headerTextColourId, dim },
                 { juce::PopupMenu::highlightedBackgroundColourId, cyan.withAlpha(0.18f) }, { juce::PopupMenu::highlightedTextColourId, text },
                 { juce::Slider::textBoxTextColourId, text }, { juce::Slider::textBoxOutlineColourId, clear },
                 { juce::Slider::textBoxBackgroundColourId, clear }, { juce::Slider::trackColourId, cyan },
                 { juce::Slider::textBoxHighlightColourId, cyan.withAlpha(0.35f) },
                 { juce::ToggleButton::textColourId, text }, { juce::Label::textColourId, text },
                 { juce::ListBox::backgroundColourId, clear }, { juce::TableHeaderComponent::textColourId, dim },
                 { juce::TextEditor::backgroundColourId, well }, { juce::TextEditor::outlineColourId, lineColour },
                 { juce::TextEditor::focusedOutlineColourId, cyan }, { juce::TextEditor::textColourId, text },
                 { juce::TextEditor::highlightColourId, cyan.withAlpha(0.35f) }, { juce::TextEditor::highlightedTextColourId, text },
                 { juce::CaretComponent::caretColourId, cyan }, { juce::ScrollBar::thumbColourId, faint },
                 { juce::AlertWindow::backgroundColourId, panel }, { juce::AlertWindow::outlineColourId, faint }, { juce::AlertWindow::textColourId, text },
                 { juce::ProgressBar::backgroundColourId, clear }, { juce::ProgressBar::foregroundColourId, red } })
            setColour(id, colour);
    }

    void Look::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour& colour, bool over, bool down)
    {
        const auto r = b.getLocalBounds().toFloat().reduced(0.5f);
        const auto filled = colour != raised;
        g.setColour(colour.brighter(! b.isEnabled() ? 0.0f : down ? 0.2f : over ? 0.1f : 0.0f).withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
        g.fillRoundedRectangle(r, controlCorner);
        if (! filled)
        {
            g.setColour(over && b.isEnabled() ? faint : lineColour.brighter(0.15f));
            g.drawRoundedRectangle(r, controlCorner, 1.0f);
        }
    }

    juce::Font Look::getTextButtonFont(juce::TextButton&, int height) { return font(height > 36 ? 15.0f : 12.5f, height > 36 ? Weight::bold : Weight::semiBold); }

    void Look::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
    {
        const auto alpha = b.isEnabled() ? 1.0f : 0.4f;
        over = over && b.isEnabled();
        auto r = b.getLocalBounds().toFloat();
        const auto track = r.removeFromLeft(28.0f).withSizeKeepingCentre(28.0f, 16.0f);
        const auto on = b.getToggleState();
        g.setColour((on ? cyan : raised.brighter(over ? 0.25f : 0.12f)).withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(track, 8.0f);
        g.setColour((on ? background : dim).withMultipliedAlpha(alpha));
        g.fillEllipse(juce::Rectangle<float>(12.0f, 12.0f).withCentre({ on ? track.getRight() - 8.0f : track.getX() + 8.0f, track.getCentreY() }));
        g.setColour((on || over ? text : dim).withMultipliedAlpha(alpha));
        g.setFont(font(12.5f));
        g.drawText(b.getButtonText(), r.withTrimmedLeft(7.0f), juce::Justification::centredLeft);
    }

    //==============================================================================
    void Look::drawLinearSlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                const juce::Slider::SliderStyle style, juce::Slider& s)
    {
        const auto alpha = s.isEnabled() ? 1.0f : 0.4f;
        const auto over = s.isEnabled() && s.isMouseOverOrDragging(true);
        const auto area = juce::Rectangle<int>(x, y, w, h).toFloat();

        if (style == juce::Slider::LinearHorizontal)
        {
            // The time line: the play head of the logo on a rail.
            const auto rail = area.withSizeKeepingCentre(area.getWidth(), 4.0f);
            g.setColour(raised.brighter(0.12f).withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(rail, 2.0f);
            g.setColour(cyan.withMultipliedAlpha(alpha));
            g.fillRoundedRectangle(rail.withRight(juce::jmax(rail.getX(), pos)), 2.0f);
            g.setColour(text.withMultipliedAlpha(alpha));
            const auto cy = area.getCentreY();
            g.fillRoundedRectangle(pos - 1.0f, cy - 11.0f, 2.0f, 22.0f, 1.0f);
            juce::Path play;
            play.addTriangle(pos - 4.0f, cy - 6.0f, pos - 4.0f, cy + 6.0f, pos + 7.0f, cy);
            g.fillPath(play.createPathWithRoundedCorners(2.0f));
            return;
        }
        if (! s.isBar())
        {
            LookAndFeel_V4::drawLinearSlider(g, x, y, w, h, pos, minPos, maxPos, style, s);
            return;
        }

        const auto r = area.reduced(0.5f);
        g.setColour(well);
        g.fillRoundedRectangle(r, controlCorner);
        g.setColour(over ? faint : lineColour);
        g.drawRoundedRectangle(r, controlCorner, 1.0f);

        // A thin line shows where the value lies in its range.
        const auto rail = r.reduced(6.0f, 0.0f).withTop(r.getBottom() - 4.0f).withHeight(2.0f);
        g.setColour(lineColour);
        g.fillRoundedRectangle(rail, 1.0f);
        g.setColour(cyan.withAlpha((over ? 1.0f : 0.8f) * alpha));
        g.fillRoundedRectangle(rail.withWidth(rail.getWidth() * (float) s.valueToProportionOfLength(s.getValue())), 1.0f);
    }

    juce::Label* Look::createSliderTextBox(juce::Slider& s)
    {
        auto* l = LookAndFeel_V4::createSliderTextBox(s);
        l->setFont(font(12.5f, Weight::semiBold));
        l->setMinimumHorizontalScale(1.0f);
        if (s.isBar())
            l->setBorderSize({ 0, 4, 2, 4 });
        else
            l->setColour(juce::Label::outlineColourId, lineColour);
        return l;
    }

    //==============================================================================
    void Look::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
    {
        const auto alpha = box.isEnabled() ? 1.0f : 0.4f;
        const auto r = juce::Rectangle<int>(w, h).toFloat().reduced(0.5f);
        g.setColour(box.findColour(juce::ComboBox::backgroundColourId).withMultipliedAlpha(alpha));
        g.fillRoundedRectangle(r, controlCorner);
        g.setColour(box.isEnabled() && box.isMouseOver(true) ? faint : lineColour.brighter(0.15f));
        g.drawRoundedRectangle(r, controlCorner, 1.0f);
        juce::Path arrow;
        const auto cx = r.getRight() - 14.0f, cy = r.getCentreY();
        arrow.startNewSubPath(cx - 4.0f, cy - 2.0f);
        arrow.lineTo(cx, cy + 2.0f);
        arrow.lineTo(cx + 4.0f, cy - 2.0f);
        g.setColour(dim.withMultipliedAlpha(alpha));
        g.strokePath(arrow, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font Look::getComboBoxFont(juce::ComboBox&) { return font(12.5f, Weight::semiBold); }

    void Look::positionComboBoxText(juce::ComboBox& box, juce::Label& l)
    {
        l.setBounds(4, 1, box.getWidth() - 28, box.getHeight() - 2);
        l.setFont(getComboBoxFont(box));
        l.setMinimumHorizontalScale(1.0f);
    }

    juce::Font Look::getPopupMenuFont() { return font(13.0f); }

    void Look::drawPopupMenuBackground(juce::Graphics& g, int w, int h)
    {
        g.fillAll(raised);
        g.setColour(faint);
        g.drawRect(0, 0, w, h);
    }

    //==============================================================================
    juce::Rectangle<int> Look::getTooltipBounds(const juce::String& tip, juce::Point<int> pos, juce::Rectangle<int> parentArea)
    {
        const auto layout = tooltipLayout(tip);
        const auto w = (int) std::ceil(layout.getWidth()) + 20, h = (int) std::ceil(layout.getHeight()) + 14;
        return juce::Rectangle<int>(pos.x > parentArea.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                    pos.y > parentArea.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h)
            .constrainedWithin(parentArea);
    }

    void Look::drawTooltip(juce::Graphics& g, const juce::String& tip, int w, int h)
    {
        g.fillAll(raised);
        g.setColour(faint);
        g.drawRect(0, 0, w, h);
        tooltipLayout(tip).draw(g, juce::Rectangle<int>(w, h).toFloat().reduced(10.0f, 7.0f));
    }

    //==============================================================================
    void Look::drawTableHeaderBackground(juce::Graphics& g, juce::TableHeaderComponent& h)
    {
        g.setColour(lineColour);
        g.fillRect(h.getLocalBounds().removeFromBottom(1));
    }

    void Look::drawTableHeaderColumn(juce::Graphics& g, juce::TableHeaderComponent&, const juce::String& name, int, int w, int h, bool, bool, int)
    {
        g.setColour(dim);
        g.setFont(font(11.0f, Weight::semiBold));
        g.drawText(name, 12, 0, w - 14, h, juce::Justification::centredLeft);
    }

    void Look::drawScrollbar(juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool down)
    {
        const auto thumb = vertical ? juce::Rectangle<int>(x, start, w, size) : juce::Rectangle<int>(start, y, size, h);
        g.setColour(faint.withAlpha(over || down ? 0.9f : 0.5f));
        g.fillRoundedRectangle(thumb.toFloat().reduced(3.0f), 2.0f);
    }

    void Look::fillTextEditorBackground(juce::Graphics& g, int w, int h, juce::TextEditor& e)
    {
        g.setColour(e.findColour(juce::TextEditor::backgroundColourId));
        g.fillRoundedRectangle(0.0f, 0.0f, (float) w, (float) h, controlCorner);
    }

    void Look::drawTextEditorOutline(juce::Graphics& g, int w, int h, juce::TextEditor& e)
    {
        g.setColour(e.findColour(e.hasKeyboardFocus(true) && ! e.isReadOnly() ? juce::TextEditor::focusedOutlineColourId
                                                                              : juce::TextEditor::outlineColourId));
        g.drawRoundedRectangle(juce::Rectangle<int>(w, h).toFloat().reduced(0.5f), controlCorner, 1.0f);
    }

    void Look::drawProgressBar(juce::Graphics& g, juce::ProgressBar&, int w, int h, double progress, const juce::String& textToShow)
    {
        auto r = juce::Rectangle<int>(w, h).toFloat();
        const auto label = r.removeFromRight(42.0f);
        const auto rail = r.withSizeKeepingCentre(r.getWidth(), 4.0f);
        g.setColour(raised.brighter(0.12f));
        g.fillRoundedRectangle(rail, 2.0f);
        if (progress <= 0.0)
            return;
        g.setColour(red);
        g.fillRoundedRectangle(rail.withWidth(rail.getWidth() * (float) juce::jmin(1.0, progress)), 2.0f);
        g.setColour(text);
        g.setFont(font(12.0f, Weight::semiBold));
        g.drawText(textToShow, label, juce::Justification::centredRight, false);
    }

    //==============================================================================
    int Look::getTabButtonBestWidth(juce::TabBarButton&, int) { return 104; }

    void Look::drawTabbedButtonBarBackground(juce::TabbedButtonBar& bar, juce::Graphics& g) { drawCard(g, bar.getLocalBounds().toFloat()); }

    void Look::drawTabButton(juce::TabBarButton& b, juce::Graphics& g, bool over, bool)
    {
        const auto r = b.getLocalBounds().toFloat().reduced(3.0f);
        const auto on = b.isFrontTab();
        if (on || over)
        {
            g.setColour(on ? cyan : raised.brighter(0.05f));
            g.fillRoundedRectangle(r, corner - 2.0f);
        }
        g.setColour(on ? background : text);
        g.setFont(font(13.5f, Weight::semiBold));
        g.drawText(b.getButtonText(), r, juce::Justification::centred);
    }

    //==============================================================================
    void Look::drawAlertBox(juce::Graphics& g, juce::AlertWindow& alert, const juce::Rectangle<int>&, juce::TextLayout& layout)
    {
        const auto bounds = alert.getLocalBounds();
        g.setColour(alert.findColour(juce::AlertWindow::backgroundColourId));
        g.fillRoundedRectangle(bounds.toFloat(), corner);
        g.setColour(alert.findColour(juce::AlertWindow::outlineColourId));
        g.drawRoundedRectangle(bounds.toFloat().reduced(0.5f), corner, 1.0f);

        // AlertWindow keeps 80 pixels for the icon.
        auto area = bounds.withTrimmedTop(26);
        const auto type = alert.getAlertType();
        if (type != juce::MessageBoxIconType::NoIcon)
        {
            const auto circle = area.removeFromLeft(80).toFloat().withHeight(36.0f).withSizeKeepingCentre(36.0f, 36.0f);
            const auto warning = type == juce::MessageBoxIconType::WarningIcon;
            g.setColour(warning ? amber : cyan);
            g.drawEllipse(circle.reduced(1.0f), 2.0f);
            g.setFont(font(19.0f, Weight::bold));
            g.drawText(warning ? "!" : type == juce::MessageBoxIconType::InfoIcon ? "i" : "?", circle, juce::Justification::centred, false);
        }
        layout.draw(g, area.toFloat());
    }

    juce::Font Look::getAlertWindowTitleFont() { return font(17.0f, Weight::bold); }
    juce::Font Look::getAlertWindowMessageFont() { return font(13.0f); }
    juce::Font Look::getAlertWindowFont() { return font(12.5f); }
}
