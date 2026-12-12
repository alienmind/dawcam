#pragma once

#include <juce_graphics/juce_graphics.h>
#include <atomic>
#include <memory>

/** One take's MP4 file, as seen by the capture thread. Fields below `closed` are written by
    the capture thread before it sets `closed`. */
struct VideoTake
{
    juce::File file;

    std::atomic<bool> stopRequested { false };
    std::atomic<bool> closed { false };

    // Valid once closed.
    bool started = false;
    juce::int64 firstFrameTicks = 0;   // Time::getHighResolutionTicks() of the first frame
    juce::String clockSource;          // what firstFrameTicks measures, for the take .log
    juce::int64 framesWritten = 0;
    double durationSeconds = 0.0;      // last frame time minus first frame time
    int width = 0, height = 0;
    double fps = 0.0;
    int bitrate = 0;
    juce::String error;
};

/**
    Webcam preview and recording through Windows Media Foundation.

    One thread owns the camera: an IMFCaptureEngine preview stream delivers NV12 frames,
    kept on the GPU through a D3D11 device manager like the Camera app, Chrome and Teams do.
    They feed both the preview image and, while a take is active, an IMFSinkWriter that
    encodes H.264 into MP4. The camera is opened once, so preview and recording never
    compete for it.

    All Media Foundation calls happen on that thread. The engine's callbacks run on Media
    Foundation's threads and only queue frames and events for it. Other threads post
    requests and read published results.

    Do not go back to an IMFSourceReader with system memory frames: on the built-in Intel
    Lunar Lake MIPI camera it crashed Windows. This path runs it fine (doc/FACTS.md).

    JUCE's CameraDevice is not used: on Windows it records WMV through DirectShow at a fixed
    894,960 bit/s. See doc/FACTS.md.
*/
class VideoCapture
{
public:
    VideoCapture();
    ~VideoCapture();

    static juce::String getFileExtension() { return ".mp4"; }

    //==========================================================================
    // Any thread

    juce::StringArray getDeviceNames() const;
    void refreshDevices();

    /** H.264 bitrate. Read when a take starts. */
    enum class Quality { standard = 0, high = 1, max = 2 };
    void setQuality(Quality q) noexcept;

    /** One line per camera: name and symbolic link. Enumerates only, never
        activates a camera, so it is safe to run anywhere. For LiveCamTests --list-cameras. */
    static juce::StringArray describeDevices();

    //==========================================================================
    // Message thread. Nothing touches the camera until open() is called: the plugin only
    // opens it while its editor is on screen, never from a constructor or a state restore.

    /** Starts the camera thread (if needed) and opens this camera, or the first one if the
        name is empty or missing. */
    void open(const juce::String& name);

    /** Finalizes any take in progress (the file is kept), fails queued ones, releases the
        camera and stops the camera thread. Blocks until done. */
    void close();

    /** True between open() and close(). */
    bool isOpen() const;

    //==========================================================================
    // Any thread

    /** Name of the camera that is open, empty if none. */
    juce::String getOpenDeviceName() const;

    /** Short description of the open format, e.g. "1920x1080 30 fps". */
    juce::String getFormatDescription() const;

    /** Empty when the camera is fine. */
    juce::String getError() const;

    /** The preview is only converted while someone wants it (the editor is open). */
    void setPreviewWanted(bool shouldConvert) noexcept;

    /** Latest preview frame, at most 640 pixels wide. The serial changes with each new frame. */
    juce::Image getPreview(int& serial) const;

    //==========================================================================
    // Control thread

    /** Starts writing at the next frame. Requests are handled in order, so a start after a
        stop begins as soon as the previous file is finalized. When the camera is closed the
        take is closed at once with an error. */
    void startRecording(std::shared_ptr<VideoTake> take);

    /** The capture thread finalizes the file and then sets take->closed. */
    void stopRecording(std::shared_ptr<VideoTake> take);

    struct Impl;

private:
    std::unique_ptr<Impl> impl;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VideoCapture)
};
