#pragma once

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#include "Edit/MediaIO.h"

/**
    Decodes a take's frames on its own thread for the preview: one frame on a seek, or frames in
    real time while playing. The decoder lives on this thread only (Media Foundation per thread).
    onFrame is called on the message thread when a new frame is ready.
*/
class FramePlayer : private juce::Thread, private juce::AsyncUpdater
{
public:
    struct Info
    {
        bool open = false;
        juce::String error;
        int width = 0, height = 0;
        double duration = 0.0, fps = 30.0;
    };

    FramePlayer();
    ~FramePlayer() override;

    void open(const juce::File& file);
    void seek(double seconds);
    void setPlaying(bool shouldPlay);
    bool isPlaying() const noexcept { return playing.load(); }

    Info getInfo() const;
    juce::Image getFrame() const;
    double getFrameTime() const;

    std::function<void()> onFrame;

private:
    void run() override;
    void handleAsyncUpdate() override;
    void publish(const juce::Image& frame, double seconds);

    mutable juce::CriticalSection lock;
    juce::File pendingOpen;
    double pendingSeek = -1.0;
    Info info;
    juce::Image shown;
    double shownTime = 0.0;
    std::atomic<bool> playing { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FramePlayer)
};
