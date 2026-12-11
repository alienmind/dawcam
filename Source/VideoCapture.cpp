#include "VideoCapture.h"

#include <juce_core/juce_core.h>
#include <deque>

#if JUCE_WINDOWS

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
    constexpr int previewMaxWidth = 640;
    constexpr UINT32 maxCaptureWidth = 1920;
    constexpr UINT32 maxCaptureHeight = 1080;

    // H.264 bits per pixel per frame. 0.25 gives about 15.5 Mbit/s at 1080p30, well above
    // what a webcam image needs, so the encoder is never the quality limit.
    constexpr double bitsPerPixel = 0.25;

    juce::String hr2s(HRESULT hr)
    {
        return "0x" + juce::String::toHexString((juce::uint32) hr);
    }

    juce::String subtypeName(const GUID& g)
    {
        if (g == MFVideoFormat_NV12)  return "NV12";
        if (g == MFVideoFormat_YUY2)  return "YUY2";
        if (g == MFVideoFormat_MJPG)  return "MJPG";
        if (g == MFVideoFormat_RGB32) return "RGB32";
        if (g == MFVideoFormat_RGB24) return "RGB24";
        if (g == MFVideoFormat_I420)  return "I420";
        if (g == MFVideoFormat_H264)  return "H264";
        return "other";
    }

    // Higher is better at equal size and rate: NV12 needs no conversion at all.
    int subtypeRank(const GUID& g)
    {
        if (g == MFVideoFormat_NV12) return 3;
        if (g == MFVideoFormat_YUY2) return 2;
        if (g == MFVideoFormat_MJPG) return 1;
        return 0;
    }

    struct DeviceList
    {
        IMFActivate** devices = nullptr;
        UINT32 count = 0;

        DeviceList()
        {
            ComPtr<IMFAttributes> attrs;
            if (FAILED(MFCreateAttributes(&attrs, 1)))
                return;
            attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
            if (FAILED(MFEnumDeviceSources(attrs.Get(), &devices, &count)))
            {
                devices = nullptr;
                count = 0;
            }
        }

        ~DeviceList()
        {
            for (UINT32 i = 0; i < count; ++i)
                devices[i]->Release();
            CoTaskMemFree(devices);
        }

        juce::String name(UINT32 i) const
        {
            WCHAR* text = nullptr;
            UINT32 len = 0;
            juce::String result;
            if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &text, &len)))
            {
                result = juce::String(text);
                CoTaskMemFree(text);
            }
            return result;
        }

        JUCE_DECLARE_NON_COPYABLE(DeviceList)
    };
}

//==============================================================================
struct VideoCapture::Impl : public juce::Thread
{
    // The thread is not started here: VideoCapture::open() starts it, close() stops it.
    Impl() : juce::Thread("LiveCam camera") {}

    ~Impl() override
    {
        stop();
    }

    /** Message thread. */
    void start(const juce::String& name)
    {
        {
            const juce::ScopedLock sl(lock);
            requestedName = name;
            openRequested = true;
            refreshRequested = true;
            accepting = true;
        }

        if (! isThreadRunning())
            startThread();
        else
            notify();
    }

    /** Message thread. Blocks until the camera thread has finalized and exited. */
    void stop()
    {
        {
            const juce::ScopedLock sl(lock);
            accepting = false;
        }

        signalThreadShouldExit();
        notify();
        stopThread(8000);

        // A start pushed just before `accepting` went false, after the thread drained the queue.
        failQueued("camera closed");
    }

    //==========================================================================
    // Shared state, guarded by `lock`.
    juce::CriticalSection lock;
    juce::StringArray deviceNames;
    juce::String openName, formatText, error;
    juce::String requestedName;
    bool openRequested = false;
    bool refreshRequested = true;
    bool accepting = false;   // true between start() and stop(): startRecording is allowed
    std::deque<std::shared_ptr<VideoTake>> startQueue;

    juce::SpinLock previewLock;
    juce::Image preview;
    int previewSerial = 0;
    std::atomic<bool> previewWanted { false };

    void setError(const juce::String& e)
    {
        const juce::ScopedLock sl(lock);
        error = e;
    }

    //==========================================================================
    // Capture thread only.
    ComPtr<IMFMediaSource> source;
    ComPtr<IMFSourceReader> reader;
    UINT32 width = 0, height = 0, rateNum = 30, rateDen = 1;

    std::shared_ptr<VideoTake> active;
    ComPtr<IMFSinkWriter> writer;
    DWORD streamIndex = 0;
    LONGLONG baseTime = -1, lastTime = 0;

    double fps() const { return rateDen > 0 ? (double) rateNum / (double) rateDen : 30.0; }

    void run() override
    {
        const auto comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const auto mfResult = MFStartup(MF_VERSION);

        if (FAILED(mfResult))
            setError("Media Foundation did not start (" + hr2s(mfResult) + ")");

        while (! threadShouldExit())
        {
            if (SUCCEEDED(mfResult))
                handleRequests();

            if (reader != nullptr)
                readOneFrame();
            else
                wait(100);
        }

        // Closing the window ends a take normally: the file written so far is kept.
        finalizeActive({});
        failQueued("camera closed");
        closeCamera();

        {
            const juce::SpinLock::ScopedLockType sl(previewLock);
            preview = {};
            ++previewSerial;
        }

        if (SUCCEEDED(mfResult))
            MFShutdown();
        if (SUCCEEDED(comResult))
            CoUninitialize();
    }

    void handleRequests()
    {
        bool refresh = false, open = false;
        juce::String name;
        {
            const juce::ScopedLock sl(lock);
            std::swap(refresh, refreshRequested);
            std::swap(open, openRequested);
            name = requestedName;
        }

        if (refresh)
            enumerate();

        if (open)
        {
            finalizeActive("camera changed during the take");
            closeCamera();
            openCamera(name);
        }

        if (active != nullptr && active->stopRequested.load())
            finalizeActive({});

        while (active == nullptr)
        {
            std::shared_ptr<VideoTake> next;
            {
                const juce::ScopedLock sl(lock);
                if (startQueue.empty())
                    break;
                next = startQueue.front();
                startQueue.pop_front();
            }

            if (next->stopRequested.load())
                closeTake(*next, {});
            else if (reader == nullptr)
                closeTake(*next, "no camera open");
            else
                beginTake(next);
        }
    }

    void failQueued(const juce::String& reason)
    {
        std::deque<std::shared_ptr<VideoTake>> queued;
        {
            const juce::ScopedLock sl(lock);
            queued.swap(startQueue);
        }
        for (auto& t : queued)
            closeTake(*t, reason);
    }

    static void closeTake(VideoTake& t, const juce::String& reason)
    {
        if (reason.isNotEmpty() && t.error.isEmpty())
            t.error = reason;
        t.closed.store(true);
    }

    //==========================================================================
    void enumerate()
    {
        DeviceList list;
        juce::StringArray names;
        for (UINT32 i = 0; i < list.count; ++i)
            names.add(list.name(i));

        const juce::ScopedLock sl(lock);
        deviceNames = names;
    }

    void openCamera(const juce::String& wanted)
    {
        DeviceList list;
        juce::StringArray names;
        for (UINT32 i = 0; i < list.count; ++i)
            names.add(list.name(i));

        {
            const juce::ScopedLock sl(lock);
            deviceNames = names;
        }

        if (list.count == 0)
        {
            setError("No camera found");
            return;
        }

        auto index = names.indexOf(wanted);
        if (index < 0)
            index = 0;

        auto hr = list.devices[index]->ActivateObject(IID_PPV_ARGS(&source));
        if (FAILED(hr))
        {
            setError("Could not open " + names[index] + " (" + hr2s(hr) + "). Is another app using it?");
            source.Reset();
            return;
        }

        ComPtr<IMFAttributes> readerAttrs;
        MFCreateAttributes(&readerAttrs, 1);
        // Lets the reader decode MJPG and convert YUY2 to NV12 for us.
        readerAttrs->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);

        hr = MFCreateSourceReaderFromMediaSource(source.Get(), readerAttrs.Get(), &reader);
        if (FAILED(hr))
        {
            setError("Could not read " + names[index] + " (" + hr2s(hr) + ")");
            closeCamera();
            return;
        }

        reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        reader->SetStreamSelection((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

        const auto chosen = chooseNativeType();

        ComPtr<IMFMediaType> outType;
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        hr = reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outType.Get());
        if (FAILED(hr))
        {
            setError("Camera cannot deliver NV12 (" + hr2s(hr) + ")");
            closeCamera();
            return;
        }

        readFormat();

        const juce::ScopedLock sl(lock);
        openName = names[index];
        formatText = juce::String(width) + "x" + juce::String(height) + " "
                   + juce::String(fps(), 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " fps"
                   + (chosen.isNotEmpty() ? " (" + chosen + ")" : juce::String());
        error = {};
    }

    /** Picks the largest size up to 1080p, preferring 24 fps or more. Returns the subtype. */
    juce::String chooseNativeType()
    {
        ComPtr<IMFMediaType> best;
        GUID bestSubtype {};
        bool bestFast = false;
        UINT64 bestArea = 0;
        double bestRate = 0.0;
        int bestRank = -1;

        for (DWORD i = 0;; ++i)
        {
            ComPtr<IMFMediaType> type;
            if (FAILED(reader->GetNativeMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, i, &type)))
                break;

            GUID subtype {};
            UINT32 w = 0, h = 0, num = 0, den = 1;
            type->GetGUID(MF_MT_SUBTYPE, &subtype);
            MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h);
            MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &num, &den);

            if (w == 0 || h == 0 || w > maxCaptureWidth || h > maxCaptureHeight || subtypeRank(subtype) == 0)
                continue;

            const auto rate = den > 0 ? (double) num / (double) den : 0.0;
            const auto fast = rate >= 23.9;
            const auto area = (UINT64) w * h;
            const auto rank = subtypeRank(subtype);

            const auto better = std::make_tuple(fast, area, rate, rank)
                              > std::make_tuple(bestFast, bestArea, bestRate, bestRank);
            if (best == nullptr || better)
            {
                best = type;
                bestSubtype = subtype;
                bestFast = fast;
                bestArea = area;
                bestRate = rate;
                bestRank = rank;
            }
        }

        if (best == nullptr)
            return {};

        reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, best.Get());
        return subtypeName(bestSubtype);
    }

    void readFormat()
    {
        ComPtr<IMFMediaType> type;
        if (SUCCEEDED(reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type)))
        {
            MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
            if (FAILED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &rateNum, &rateDen)) || rateNum == 0 || rateDen == 0)
            {
                rateNum = 30;
                rateDen = 1;
            }
        }
    }

    void closeCamera()
    {
        reader.Reset();
        if (source != nullptr)
            source->Shutdown();
        source.Reset();
        width = height = 0;

        const juce::ScopedLock sl(lock);
        openName = {};
        formatText = {};
    }

    //==========================================================================
    void readOneFrame()
    {
        DWORD actualStream = 0, flags = 0;
        LONGLONG timestamp = 0;
        ComPtr<IMFSample> sample;

        const auto hr = reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                                           &actualStream, &flags, &timestamp, &sample);
        const auto arrivalTicks = juce::Time::getHighResolutionTicks();

        if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR) != 0 || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
        {
            const auto msg = "Camera stopped" + (FAILED(hr) ? " (" + hr2s(hr) + ")" : juce::String());
            finalizeActive(msg);
            closeCamera();
            setError(msg);
            return;
        }

        if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)
            readFormat();

        if ((flags & MF_SOURCE_READERF_STREAMTICK) != 0 && writer != nullptr && baseTime >= 0)
            writer->SendStreamTick(streamIndex, juce::jmax<LONGLONG>(0, timestamp - baseTime));

        if (sample == nullptr)
            return;

        if (previewWanted.load())
            makePreview(sample.Get());

        if (writer != nullptr)
            writeFrame(sample.Get(), timestamp, arrivalTicks);
    }

    void makePreview(IMFSample* sample)
    {
        if (width == 0 || height == 0)
            return;

        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->ConvertToContiguousBuffer(&buffer)))
            return;

        BYTE* data = nullptr;
        DWORD maxLength = 0, length = 0;
        if (FAILED(buffer->Lock(&data, &maxLength, &length)))
            return;

        // A contiguous NV12 buffer is a Y plane of `pitch` bytes per row followed by an
        // interleaved UV plane of half the rows. The Y plane can have padding rows.
        const auto pitch = (DWORD) width;
        const auto planeRows = length >= pitch * 3 / 2 ? (DWORD) (length * 2 / (pitch * 3)) : 0;

        if (planeRows >= height)
        {
            const auto step = (int) std::ceil((double) width / previewMaxWidth);
            const auto pw = (int) width / step;
            const auto ph = (int) height / step;
            juce::Image img(juce::Image::ARGB, pw, ph, false, juce::SoftwareImageType());

            {
                const juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
                const BYTE* uvPlane = data + (size_t) planeRows * pitch;

                for (int y = 0; y < ph; ++y)
                {
                    const auto sy = y * step;
                    const BYTE* yRow = data + (size_t) sy * pitch;
                    const BYTE* uvRow = uvPlane + (size_t) (sy / 2) * pitch;
                    auto* dest = bd.getLinePointer(y);

                    for (int x = 0; x < pw; ++x)
                    {
                        const auto sx = x * step;
                        const int c = (int) yRow[sx] - 16;
                        const int d = (int) uvRow[sx & ~1] - 128;
                        const int e = (int) uvRow[(sx & ~1) + 1] - 128;

                        // BT.601 studio range. Good enough for a preview.
                        const auto r = juce::jlimit(0, 255, (298 * c + 409 * e + 128) >> 8);
                        const auto g = juce::jlimit(0, 255, (298 * c - 100 * d - 208 * e + 128) >> 8);
                        const auto b = juce::jlimit(0, 255, (298 * c + 516 * d + 128) >> 8);

                        reinterpret_cast<juce::PixelARGB*>(dest + x * bd.pixelStride)
                            ->setARGB(255, (juce::uint8) r, (juce::uint8) g, (juce::uint8) b);
                    }
                }
            }

            const juce::SpinLock::ScopedLockType sl(previewLock);
            preview = img;
            ++previewSerial;
        }

        buffer->Unlock();
    }

    //==========================================================================
    bool createWriter(const juce::File& file, bool hardware, juce::String& failure)
    {
        writer.Reset();

        ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(&attrs, 2);
        attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware ? TRUE : FALSE);
        // Live capture: never let the writer hold back the reader.
        attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);

        auto hr = MFCreateSinkWriterFromURL(file.getFullPathName().toWideCharPointer(), nullptr, attrs.Get(), &writer);
        if (FAILED(hr))
        {
            failure = "cannot create " + file.getFileName() + " (" + hr2s(hr) + ")";
            return false;
        }

        const auto bitrate = (UINT32) juce::jlimit(2.0e6, 40.0e6, width * (double) height * fps() * bitsPerPixel);

        ComPtr<IMFMediaType> outType;
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        outType->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
        MFSetAttributeSize(outType.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(outType.Get(), MF_MT_FRAME_RATE, rateNum, rateDen);
        MFSetAttributeRatio(outType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        hr = writer->AddStream(outType.Get(), &streamIndex);
        if (FAILED(hr))
        {
            failure = "H.264 encoder rejected " + formatText + " (" + hr2s(hr) + ")";
            writer.Reset();
            return false;
        }

        ComPtr<IMFMediaType> readerType, inType;
        reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &readerType);
        MFCreateMediaType(&inType);
        readerType->CopyAllItems(inType.Get());

        hr = writer->SetInputMediaType(streamIndex, inType.Get(), nullptr);
        if (FAILED(hr))
        {
            failure = "H.264 encoder rejected NV12 input (" + hr2s(hr) + ")";
            writer.Reset();
            return false;
        }

        hr = writer->BeginWriting();
        if (FAILED(hr))
        {
            failure = "cannot start writing (" + hr2s(hr) + ")";
            writer.Reset();
            return false;
        }

        if (active != nullptr)
            active->bitrate = (int) bitrate;
        return true;
    }

    void beginTake(std::shared_ptr<VideoTake> take)
    {
        active = std::move(take);
        baseTime = -1;
        lastTime = 0;

        juce::String failure;
        // Hardware encoders do not take every input type, so fall back to the software MFT.
        if (! createWriter(active->file, true, failure))
        {
            active->file.deleteFile();
            if (! createWriter(active->file, false, failure))
            {
                active->file.deleteFile();
                closeTake(*active, failure);
                active.reset();
            }
        }
    }

    void writeFrame(IMFSample* sample, LONGLONG timestamp, juce::int64 arrivalTicks)
    {
        if (baseTime < 0)
        {
            baseTime = timestamp;
            active->started = true;
            active->firstFrameTicks = arrivalTicks;
            active->clockSource = "frame arrival";

            // The device timestamp is QPC time in 100 ns units. Use it only if it lands just
            // before the arrival time, which is what a capture time should do.
            UINT64 deviceTime = 0;
            if (SUCCEEDED(sample->GetUINT64(MFSampleExtension_DeviceTimestamp, &deviceTime)))
            {
                const auto perSecond = (double) juce::Time::getHighResolutionTicksPerSecond();
                const auto deviceTicks = (juce::int64) ((double) deviceTime * perSecond / 1.0e7);
                const auto lead = (double) (arrivalTicks - deviceTicks) / perSecond;
                if (lead >= 0.0 && lead < 1.0)
                {
                    active->firstFrameTicks = deviceTicks;
                    active->clockSource = "camera timestamp, " + juce::String(lead * 1000.0, 1) + " ms before arrival";
                }
            }
        }

        const auto rebased = timestamp - baseTime;
        sample->SetSampleTime(rebased);

        const auto hr = writer->WriteSample(streamIndex, sample);
        if (FAILED(hr))
        {
            finalizeActive("video write failed (" + hr2s(hr) + ")");
            return;
        }

        lastTime = rebased;
        ++active->framesWritten;
    }

    void finalizeActive(const juce::String& reason)
    {
        if (active == nullptr)
            return;

        juce::String failure = reason;

        if (writer != nullptr)
        {
            if (active->framesWritten > 0)
            {
                const auto hr = writer->Finalize();
                if (FAILED(hr) && failure.isEmpty())
                    failure = "could not finalize the MP4 (" + hr2s(hr) + ")";
            }
            writer.Reset();
        }

        if (active->framesWritten == 0)
        {
            active->file.deleteFile();
            if (failure.isEmpty())
                failure = "no video frames arrived";
        }

        active->width = (int) width;
        active->height = (int) height;
        active->fps = fps();
        active->durationSeconds = active->framesWritten > 0 ? (double) lastTime / 1.0e7 + 1.0 / fps() : 0.0;
        closeTake(*active, failure);
        active.reset();
        baseTime = -1;
    }
};

//==============================================================================
VideoCapture::VideoCapture() : impl(std::make_unique<Impl>()) {}
VideoCapture::~VideoCapture() = default;

juce::StringArray VideoCapture::getDeviceNames() const
{
    const juce::ScopedLock sl(impl->lock);
    return impl->deviceNames;
}

void VideoCapture::refreshDevices()
{
    {
        const juce::ScopedLock sl(impl->lock);
        impl->refreshRequested = true;
    }
    impl->notify();
}

void VideoCapture::open(const juce::String& name)
{
    JUCE_ASSERT_MESSAGE_THREAD
    impl->start(name);
}

void VideoCapture::close()
{
    JUCE_ASSERT_MESSAGE_THREAD
    impl->stop();
}

bool VideoCapture::isOpen() const
{
    const juce::ScopedLock sl(impl->lock);
    return impl->accepting;
}

juce::String VideoCapture::getOpenDeviceName() const
{
    const juce::ScopedLock sl(impl->lock);
    return impl->openName;
}

juce::String VideoCapture::getFormatDescription() const
{
    const juce::ScopedLock sl(impl->lock);
    return impl->formatText;
}

juce::String VideoCapture::getError() const
{
    const juce::ScopedLock sl(impl->lock);
    return impl->error;
}

void VideoCapture::setPreviewWanted(bool shouldConvert) noexcept
{
    impl->previewWanted.store(shouldConvert);
}

juce::Image VideoCapture::getPreview(int& serial) const
{
    const juce::SpinLock::ScopedLockType sl(impl->previewLock);
    serial = impl->previewSerial;
    return impl->preview;
}

void VideoCapture::startRecording(std::shared_ptr<VideoTake> take)
{
    {
        const juce::ScopedLock sl(impl->lock);
        if (impl->accepting)
        {
            impl->startQueue.push_back(std::move(take));
            take = nullptr;
        }
    }

    if (take != nullptr)
        Impl::closeTake(*take, "camera closed");
    else
        impl->notify();
}

void VideoCapture::stopRecording(std::shared_ptr<VideoTake> take)
{
    take->stopRequested.store(true);
    impl->notify();
}

#else

//==============================================================================
// Other platforms: no capture yet. Every take closes at once with an error.
struct VideoCapture::Impl {};

VideoCapture::VideoCapture() : impl(std::make_unique<Impl>()) {}
VideoCapture::~VideoCapture() = default;
juce::StringArray VideoCapture::getDeviceNames() const { return {}; }
void VideoCapture::refreshDevices() {}
void VideoCapture::open(const juce::String&) {}
void VideoCapture::close() {}
bool VideoCapture::isOpen() const { return false; }
juce::String VideoCapture::getOpenDeviceName() const { return {}; }
juce::String VideoCapture::getFormatDescription() const { return {}; }
juce::String VideoCapture::getError() const { return "Video capture is only implemented on Windows"; }
void VideoCapture::setPreviewWanted(bool) noexcept {}
juce::Image VideoCapture::getPreview(int& serial) const { serial = 0; return {}; }

void VideoCapture::startRecording(std::shared_ptr<VideoTake> take)
{
    take->error = "video capture is only implemented on Windows";
    take->closed.store(true);
}

void VideoCapture::stopRecording(std::shared_ptr<VideoTake>) {}

#endif
