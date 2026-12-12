#include "EditModel.h"

namespace Edit
{
    namespace
    {
        constexpr double overlayRampSeconds = 0.5;

        juce::Font titleFont(float height)
        {
            return juce::Font(juce::FontOptions(height, juce::Font::bold));
        }
    }

    juce::String titleFromTakeName(const juce::File& take)
    {
        // TakeFiles::baseNameFor: "<set>_YYYYMMDD_HHMMSS", maybe "_2" for a second take that second.
        auto name = take.getFileNameWithoutExtension();
        if (name.endsWith("_video"))
            name = name.dropLastCharacters(6);

        auto parts = juce::StringArray::fromTokens(name, "_", {});
        if (parts.size() >= 4 && parts[parts.size() - 1].containsOnly("0123456789")
            && parts[parts.size() - 1].length() <= 3 && parts[parts.size() - 2].length() == 6)
            parts.remove(parts.size() - 1);   // the _2, _3 of uniqueBase

        if (parts.size() < 3)
            return {};
        const auto& time = parts[parts.size() - 1];
        const auto& date = parts[parts.size() - 2];
        if (date.length() != 8 || time.length() != 6 || ! date.containsOnly("0123456789") || ! time.containsOnly("0123456789"))
            return {};

        parts.removeRange(parts.size() - 2, 2);
        const auto set = parts.joinIntoString("_");
        return set == "dawcam" ? juce::String() : set;
    }

    float overlayOpacity(const Settings& s, double t, double duration)
    {
        const auto length = juce::jmin(s.overlaySeconds, duration * 0.5);
        if (length <= 0.0)
            return 0.0f;

        auto window = [&](double from, double to)
        {
            if (t < from || t > to)
                return 0.0;
            const auto ramp = juce::jmin(overlayRampSeconds, (to - from) * 0.5);
            return juce::jmin(1.0, (t - from) / ramp, (to - t) / ramp);
        };

        // The intro title waits for the fade in to be half done, the outro one leaves as the fade out starts.
        double level = 0.0;
        if (s.atIntro)
            level = juce::jmax(level, window(s.fadeInSeconds * 0.5, s.fadeInSeconds * 0.5 + length));
        if (s.atOutro)
            level = juce::jmax(level, window(duration - s.fadeOutSeconds - length, duration - s.fadeOutSeconds * 0.5));
        return (float) juce::jlimit(0.0, 1.0, level);
    }

    float fadeLevel(const Settings& s, double t, double duration)
    {
        double level = 1.0;
        if (s.fadeInSeconds > 0.0)
            level = juce::jmin(level, t / s.fadeInSeconds);
        if (s.fadeOutSeconds > 0.0)
            level = juce::jmin(level, (duration - t) / s.fadeOutSeconds);
        return (float) juce::jlimit(0.0, 1.0, level);
    }

    juce::Rectangle<float> titleBounds(juce::Rectangle<float> area, const Settings& s)
    {
        const auto height = area.getHeight() * s.titleHeight;
        const auto font = titleFont(height);
        const auto width = juce::jmin(area.getWidth() * 0.95f,
                                      juce::GlyphArrangement::getStringWidth(font, s.title) + height * 0.6f);
        const juce::Point<float> centre(area.getX() + area.getWidth() * s.titleCentre.x,
                                        area.getY() + area.getHeight() * s.titleCentre.y);
        return juce::Rectangle<float>(width, height * 1.4f).withCentre(centre);
    }

    juce::Rectangle<float> imageBounds(juce::Rectangle<float> area, const Settings& s, const juce::Image& image)
    {
        if (! image.isValid())
            return {};
        const auto width = area.getWidth() * s.imageWidth;
        const auto height = width * (float) image.getHeight() / (float) image.getWidth();
        const juce::Point<float> centre(area.getX() + area.getWidth() * s.imageCentre.x,
                                        area.getY() + area.getHeight() * s.imageCentre.y);
        return juce::Rectangle<float>(width, height).withCentre(centre);
    }

    void drawOverlays(juce::Graphics& g, juce::Rectangle<float> area, const Settings& s,
                      const juce::Image& image, float opacity)
    {
        if (opacity <= 0.0f)
            return;

        if (image.isValid())
        {
            g.setOpacity(opacity);
            g.drawImage(image, imageBounds(area, s, image), juce::RectanglePlacement::stretchToFit);
            g.setOpacity(1.0f);
        }

        if (s.titleOn && s.title.trim().isNotEmpty())
        {
            const auto box = titleBounds(area, s);
            const auto height = area.getHeight() * s.titleHeight;
            g.setFont(titleFont(height));

            // A soft shadow so white text reads on a bright room.
            g.setColour(juce::Colours::black.withAlpha(0.55f * opacity));
            g.drawFittedText(s.title, box.translated(height * 0.04f, height * 0.05f).toNearestInt(),
                             juce::Justification::centred, 1, 0.8f);
            g.setColour(juce::Colours::white.withAlpha(opacity));
            g.drawFittedText(s.title, box.toNearestInt(), juce::Justification::centred, 1, 0.8f);
        }
    }
}
