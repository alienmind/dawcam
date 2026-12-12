#pragma once

#include <juce_graphics/juce_graphics.h>

/**
    What the take editor changes in a take, and the pure maths of it: when the titles show, how
    deep the fades are, and how the overlays are drawn. The preview and the render both draw with
    drawOverlays(), so what the editor shows is what the file gets.
*/
namespace Edit
{
    struct Settings
    {
        // Title: drawn over the picture at the intro and/or the outro.
        bool titleOn = true;
        juce::String title;
        juce::Point<float> titleCentre { 0.5f, 0.5f };   // 0..1 of the picture
        float titleHeight = 0.09f;                       // text height, 0..1 of the picture height

        // A picture (a PNG with transparency, a logo), shown when the title shows.
        juce::File image;
        juce::Point<float> imageCentre { 0.5f, 0.3f };
        float imageWidth = 0.25f;                        // 0..1 of the picture width

        bool atIntro = true, atOutro = true;
        double overlaySeconds = 4.0;                     // how long the title and picture stay, each end

        // From and to black, picture and sound together. 0 = none.
        double fadeInSeconds = 1.0, fadeOutSeconds = 1.0;

        // Another audio file instead of the take's own, e.g. the set rendered again at higher quality.
        juce::File replacementAudio;
        double replacementOffsetSeconds = 0.0;           // where in that file the first video frame is
        bool losslessAudio = false;                      // ALAC instead of AAC
    };

    /** The set name a take file was named after: "Piano_20261212_214500.mp4" -> "Piano". Empty
        for "dawcam_..." and for names this plugin did not make. */
    juce::String titleFromTakeName(const juce::File& take);

    /** 0..1 opacity of the title and picture at time t of a video `duration` seconds long. They come
        in and out over 0.5 s. */
    float overlayOpacity(const Settings& s, double t, double duration);

    /** 0..1 level of picture and sound at time t: 0 is black and silent. */
    float fadeLevel(const Settings& s, double t, double duration);

    /** Draws the title and picture at `opacity` over `area` (the picture's rectangle on screen or in
        the frame). `image` is the loaded Settings::image, or invalid. */
    void drawOverlays(juce::Graphics& g, juce::Rectangle<float> area, const Settings& s,
                      const juce::Image& image, float opacity);

    /** Where the title and picture are drawn in `area`, for hit testing when dragging them. */
    juce::Rectangle<float> titleBounds(juce::Rectangle<float> area, const Settings& s);
    juce::Rectangle<float> imageBounds(juce::Rectangle<float> area, const Settings& s, const juce::Image& image);
}
