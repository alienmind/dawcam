// Stand-ins for DawCamSnapshot: a camera that opens no device and a session log that writes
// nothing. They replace Source/VideoCapture.cpp and Source/SessionLog.cpp in that target only.

#include "SnapshotFakes.h"
#include "SessionLog.h"
#include "VideoCapture.h"

namespace SnapshotFakes
{
    Camera camera;

    juce::Image scene(int w, int h)
    {
        juce::Image image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        const auto fw = (float) w, fh = (float) h;
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff6b5a4a), fw * 0.7f, fh * 0.2f, juce::Colour(0xff1d1a1c), 0.0f, fh, true));
        g.fillAll();
        g.setColour(juce::Colour(0xffe8c48a).withAlpha(0.8f));   // a lamp
        g.fillEllipse(fw * 0.8f, fh * 0.12f, fh * 0.12f, fh * 0.12f);
        g.setColour(juce::Colour(0xff2a2f3a));                    // shelves
        for (int i = 0; i < 3; ++i)
            g.fillRect(fw * 0.04f, fh * (0.2f + 0.17f * (float) i), fw * 0.24f, fh * 0.02f);
        g.setColour(juce::Colour(0xff35506b));                    // a player
        g.fillRoundedRectangle(fw * 0.37f, fh * 0.48f, fw * 0.26f, fh * 0.7f, fh * 0.1f);
        g.setColour(juce::Colour(0xffc79a7b));
        g.fillEllipse(fw * 0.445f, fh * 0.2f, fw * 0.11f, fh * 0.26f);
        juce::Path guitar;
        guitar.addEllipse(fw * 0.42f, fh * 0.66f, fw * 0.16f, fh * 0.24f);
        guitar.addRectangle(fw * 0.55f, fh * 0.75f, fw * 0.27f, fh * 0.035f);
        g.setColour(juce::Colour(0xff9c4a22));
        g.fillPath(guitar, juce::AffineTransform::rotation(-0.2f, fw * 0.5f, fh * 0.78f));
        return image;
    }
}

struct VideoCapture::Impl { juce::Image picture = SnapshotFakes::scene(640, 360); };

VideoCapture::VideoCapture() : impl(std::make_unique<Impl>()) {}
VideoCapture::~VideoCapture() = default;
juce::StringArray VideoCapture::getDeviceNames() const { return { SnapshotFakes::camera.name, "Second camera" }; }
void VideoCapture::refreshDevices() {}
void VideoCapture::setQuality(Quality) noexcept {}
juce::StringArray VideoCapture::describeDevices() { return {}; }
void VideoCapture::open(const juce::String&) {}
void VideoCapture::close() {}
bool VideoCapture::isOpen() const { return true; }
juce::String VideoCapture::getOpenDeviceName() const { return SnapshotFakes::camera.name; }
juce::String VideoCapture::getFormatDescription() const { return "1920x1080 30 fps"; }
juce::String VideoCapture::getError() const { return SnapshotFakes::camera.error; }
void VideoCapture::setPreviewWanted(bool) noexcept {}
juce::Image VideoCapture::getPreview(int& serial) const
{
    const auto& c = SnapshotFakes::camera;
    serial = c.hasPicture ? c.serial : 0;
    return ! c.hasPicture ? juce::Image() : c.picture.isValid() ? c.picture : impl->picture;
}
void VideoCapture::startRecording(std::shared_ptr<VideoTake>) {}
void VideoCapture::stopRecording(std::shared_ptr<VideoTake> take)
{
    take->error = "no camera in a snapshot";
    take->closed = true;
}

namespace SessionLog
{
    void write(const juce::String&) {}
    void instanceCreated() {}
    void instanceDestroyed() {}
    juce::File file() { return {}; }
}
