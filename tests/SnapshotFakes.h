#pragma once

#include <juce_graphics/juce_graphics.h>

namespace SnapshotFakes
{
    /** What the fake VideoCapture reports. */
    struct Camera
    {
        juce::String name { "Integrated Camera" }, error;
        bool hasPicture = true;
    };
    extern Camera camera;

    /** A drawn room with a player, in place of a camera picture. */
    juce::Image scene(int width, int height);
}
