#pragma once

#include <juce_graphics/juce_graphics.h>

namespace SnapshotFakes
{
    /** What the fake VideoCapture reports. */
    struct Camera
    {
        juce::String name { "Integrated Camera" }, error;
        bool hasPicture = true;
        juce::Image picture;   // a real picture in place of the drawn one
        int serial = 1;
    };
    extern Camera camera;

    /** A drawn room with a player, in place of a camera picture. */
    juce::Image scene(int width, int height);
}
