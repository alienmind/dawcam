#include "VideoCapture.h"
#include "SessionLog.h"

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
#include <mfcaptureengine.h>
#include <mferror.h>
#include <codecapi.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <mutex>

using Microsoft::WRL::ComPtr;

namespace
{
    constexpr int previewMaxWidth = 640;
    constexpr UINT32 maxCaptureWidth = 3840;
    constexpr UINT32 maxCaptureHeight = 2160;

    // Above 1080p the preview reads a frame back from the GPU at most this often. A 4K NV12
    // frame is about 12 MB; reading every one would cost CPU inside the DAW.
    constexpr UINT64 previewPixelsFullRate = 1920 * 1080;
    constexpr juce::uint32 previewIntervalAboveFullRateMs = 100;

    // H.264 bits per pixel per frame, indexed by VideoCapture::Quality. At 1080p30 about 6,
    // 15.5 and 31 Mbit/s; at 2160p30 about 25, 62 and 100 (clamped). High is already above
    // what a webcam image needs.
    constexpr double bitsPerPixelFor[] = { 0.10, 0.25, 0.50 };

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

        juce::String name(UINT32 i) const        { return text(i, MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME); }
        juce::String symbolicLink(UINT32 i) const { return text(i, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK); }

        juce::String text(UINT32 i, const GUID& key) const
        {
            WCHAR* value = nullptr;
            UINT32 len = 0;
            juce::String result;
            if (SUCCEEDED(devices[i]->GetAllocatedString(key, &value, &len)))
            {
                result = juce::String(value);
                CoTaskMemFree(value);
            }
            return result;
        }

        JUCE_DECLARE_NON_COPYABLE(DeviceList)
    };

    /** Where the capture engine's callbacks leave frames and events for the camera thread.
        The callbacks run on Media Foundation's own threads: they only queue and notify. */
    struct EngineMailbox
    {
        struct Frame
        {
            ComPtr<IMFSample> sample;
            juce::int64 arrivalTicks = 0;
        };

        struct Event
        {
            GUID type {};
            HRESULT status = S_OK;
        };

        // A few frames of slack. More would hold the engine's sample pool and stall it.
        static constexpr size_t maxFrames = 3;

        std::mutex mutex;
        std::deque<Frame> frames;
        std::deque<Event> events;
        juce::Thread* owner = nullptr;   // null once the camera is closing: pushes are ignored
        juce::int64 droppedFrames = 0;

        void pushFrame(IMFSample* sample, juce::int64 ticks)
        {
            const std::lock_guard<std::mutex> sl(mutex);
            if (owner == nullptr)
                return;
            if (frames.size() >= maxFrames)
                ++droppedFrames;
            else
                frames.push_back({ sample, ticks });
            owner->notify();
        }

        void pushEvent(const GUID& type, HRESULT status)
        {
            const std::lock_guard<std::mutex> sl(mutex);
            if (owner == nullptr)
                return;
            events.push_back({ type, status });
            owner->notify();
        }
    };

    class EngineCallback final : public IMFCaptureEngineOnEventCallback,
                                 public IMFCaptureEngineOnSampleCallback
    {
    public:
        explicit EngineCallback(std::shared_ptr<EngineMailbox> m) : mailbox(std::move(m)) {}

        STDMETHODIMP QueryInterface(REFIID riid, void** object) override
        {
            if (object == nullptr)
                return E_POINTER;

            if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFCaptureEngineOnEventCallback))
                *object = static_cast<IMFCaptureEngineOnEventCallback*>(this);
            else if (riid == __uuidof(IMFCaptureEngineOnSampleCallback))
                *object = static_cast<IMFCaptureEngineOnSampleCallback*>(this);
            else
            {
                *object = nullptr;
                return E_NOINTERFACE;
            }

            AddRef();
            return S_OK;
        }

        STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }

        STDMETHODIMP_(ULONG) Release() override
        {
            const auto left = --refs;
            if (left == 0)
                delete this;
            return left;
        }

        STDMETHODIMP OnEvent(IMFMediaEvent* event) override
        {
            GUID type = GUID_NULL;
            HRESULT status = S_OK;
            if (event != nullptr)
            {
                event->GetExtendedType(&type);
                event->GetStatus(&status);
            }
            mailbox->pushEvent(type, status);
            return S_OK;
        }

        STDMETHODIMP OnSample(IMFSample* sample) override
        {
            if (sample != nullptr)
                mailbox->pushFrame(sample, juce::Time::getHighResolutionTicks());
            return S_OK;
        }

    private:
        std::atomic<ULONG> refs { 1 };
        std::shared_ptr<EngineMailbox> mailbox;
    };
}

//==============================================================================
struct VideoCapture::Impl : public juce::Thread
{
    // The thread is not started here: VideoCapture::open() starts it, close() stops it.
    Impl() : juce::Thread("DawCam camera") {}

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
    std::atomic<int> quality { (int) Quality::high };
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
        SessionLog::write("camera: " + e);
        const juce::ScopedLock sl(lock);
        error = e;
    }

    //==========================================================================
    // Capture thread only.
    ComPtr<IMFMediaSource> source;
    ComPtr<ID3D11Device> d3dDevice;
    ComPtr<IMFDXGIDeviceManager> deviceManager;
    ComPtr<IMFCaptureEngine> engine;
    std::shared_ptr<EngineMailbox> mailbox;
    ComPtr<EngineCallback> callback;
    ComPtr<IMFMediaType> frameType;   // the NV12 type the preview sink delivers
    bool previewing = false;
    UINT32 width = 0, height = 0, rateNum = 30, rateDen = 1;
    juce::uint32 lastPreviewMs = 0;

    std::shared_ptr<VideoTake> active;
    ComPtr<IMFSinkWriter> writer;
    DWORD streamIndex = 0;
    LONGLONG baseTime = -1, lastTime = 0;

    double fps() const { return rateDen > 0 ? (double) rateNum / (double) rateDen : 30.0; }
    bool cameraRunning() const { return engine != nullptr && previewing; }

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

            if (cameraRunning() && handleEngineEvents())
                handleFrames();

            // OnSample and OnEvent call notify(), so this returns as soon as there is work.
            wait(cameraRunning() ? 50 : 100);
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
            else if (! cameraRunning())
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
    /** Publishes the device names and returns them. */
    juce::StringArray enumerate(const DeviceList& list)
    {
        juce::StringArray names;
        for (UINT32 i = 0; i < list.count; ++i)
            names.add(list.name(i));

        const juce::ScopedLock sl(lock);
        deviceNames = names;
        return names;
    }

    void enumerate()
    {
        DeviceList list;
        enumerate(list);
    }

    void openCamera(const juce::String& wanted)
    {
        DeviceList list;
        const auto names = enumerate(list);

        if (names.isEmpty())
        {
            setError("No camera found");
            return;
        }

        auto index = names.indexOf(wanted);
        if (index < 0)
            index = 0;

        SessionLog::write("camera: opening " + names[index] + (wanted.isNotEmpty() && names[index] != wanted ? " (" + wanted + " not found)" : juce::String()));

        auto hr = list.devices[index]->ActivateObject(IID_PPV_ARGS(&source));
        if (FAILED(hr))
        {
            setError("Could not open " + names[index] + " (" + hr2s(hr) + "). Is another app using it?");
            source.Reset();
            return;
        }

        juce::String chosen;
        const auto failure = startEngine(chosen);
        if (failure.isNotEmpty())
        {
            closeCamera();
            setError("Could not start " + names[index] + ": " + failure);
            return;
        }

        const juce::ScopedLock sl(lock);
        openName = names[index];
        formatText = juce::String(width) + "x" + juce::String(height) + " "
                   + juce::String(fps(), 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " fps"
                   + (chosen.isNotEmpty() ? " (" + chosen + ")" : juce::String())
                   + (deviceManager != nullptr ? ", GPU frames" : ", CPU frames");
        error = {};
        SessionLog::write("camera: open, " + openName + ", " + formatText);
    }

    /** A D3D11 device for the capture engine and the encoder, so frames stay on the GPU as
        they do in the Camera app, Chrome and Teams. Without one the engine still works with
        frames in system memory. */
    void createDeviceManager()
    {
        const UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        auto hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
                                    D3D11_SDK_VERSION, &d3dDevice, nullptr, nullptr);
        if (FAILED(hr))
            return;

        // The engine, the encoder and our preview readback all use the device.
        ComPtr<ID3D11Multithread> multithread;
        if (SUCCEEDED(d3dDevice.As(&multithread)))
            multithread->SetMultithreadProtected(TRUE);

        UINT token = 0;
        hr = MFCreateDXGIDeviceManager(&token, &deviceManager);
        if (SUCCEEDED(hr))
            hr = deviceManager->ResetDevice(d3dDevice.Get(), token);

        if (FAILED(hr))
        {
            deviceManager.Reset();
            d3dDevice.Reset();
        }
    }

    /** Initializes the capture engine on `source` and starts the preview stream. Returns
        an error, or an empty string on success. */
    juce::String startEngine(juce::String& chosenSubtype)
    {
        createDeviceManager();

        ComPtr<IMFCaptureEngineClassFactory> factory;
        auto hr = CoCreateInstance(CLSID_MFCaptureEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
        if (SUCCEEDED(hr))
            hr = factory->CreateInstance(CLSID_MFCaptureEngine, IID_PPV_ARGS(&engine));
        if (FAILED(hr))
            return "no capture engine (" + hr2s(hr) + ")";

        mailbox = std::make_shared<EngineMailbox>();
        mailbox->owner = this;
        callback.Attach(new EngineCallback(mailbox));

        ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(&attrs, 2);
        attrs->SetUINT32(MF_CAPTURE_ENGINE_USE_VIDEO_DEVICE_ONLY, TRUE);
        if (deviceManager != nullptr)
            attrs->SetUnknown(MF_CAPTURE_ENGINE_D3D_MANAGER, deviceManager.Get());

        hr = engine->Initialize(callback.Get(), attrs.Get(), nullptr, source.Get());
        if (SUCCEEDED(hr))
            hr = waitForEvent(MF_CAPTURE_ENGINE_INITIALIZED, 10000, true);
        if (FAILED(hr))
            return "the capture engine did not initialize (" + hr2s(hr) + ")";

        ComPtr<IMFCaptureSource> captureSource;
        hr = engine->GetSource(&captureSource);
        if (FAILED(hr))
            return "no capture source (" + hr2s(hr) + ")";

        chosenSubtype = chooseDeviceType(captureSource.Get());
        if (chosenSubtype.isEmpty())
            return "no NV12, YUY2 or MJPG format up to 2160p";

        // NV12 at the device's size and rate: what the H.264 encoder takes without conversion.
        MFCreateMediaType(&frameType);
        frameType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        frameType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        frameType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        frameType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        MFSetAttributeSize(frameType.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(frameType.Get(), MF_MT_FRAME_RATE, rateNum, rateDen);
        MFSetAttributeRatio(frameType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        ComPtr<IMFCaptureSink> sink;
        ComPtr<IMFCapturePreviewSink> previewSink;
        hr = engine->GetSink(MF_CAPTURE_ENGINE_SINK_TYPE_PREVIEW, &sink);
        if (SUCCEEDED(hr))
            hr = sink.As(&previewSink);
        if (SUCCEEDED(hr))
            hr = previewSink->RemoveAllStreams();

        DWORD sinkStream = 0;
        if (SUCCEEDED(hr))
            hr = previewSink->AddStream((DWORD) MF_CAPTURE_ENGINE_PREFERRED_SOURCE_STREAM_FOR_VIDEO_PREVIEW,
                                        frameType.Get(), nullptr, &sinkStream);
        if (SUCCEEDED(hr))
            hr = previewSink->SetSampleCallback(sinkStream, callback.Get());
        if (FAILED(hr))
            return "the preview stream refused NV12 (" + hr2s(hr) + ")";

        hr = engine->StartPreview();
        if (SUCCEEDED(hr))
            hr = waitForEvent(MF_CAPTURE_ENGINE_PREVIEW_STARTED, 10000, true);
        if (FAILED(hr))
            return "the preview did not start (" + hr2s(hr) + ")";

        previewing = true;
        return {};
    }

    /** Picks the largest size up to 2160p on the stream the driver marks for preview, the
        one the Camera app uses, preferring 24 fps or more. Returns the subtype name. */
    juce::String chooseDeviceType(IMFCaptureSource* captureSource)
    {
        const auto stream = (DWORD) MF_CAPTURE_ENGINE_PREFERRED_SOURCE_STREAM_FOR_VIDEO_PREVIEW;
        ComPtr<IMFMediaType> best;
        GUID bestSubtype {};
        bool bestFast = false;
        UINT64 bestArea = 0;
        double bestRate = 0.0;
        int bestRank = -1;
        UINT32 bestW = 0, bestH = 0, bestNum = 30, bestDen = 1;

        for (DWORD i = 0;; ++i)
        {
            ComPtr<IMFMediaType> type;
            if (FAILED(captureSource->GetAvailableDeviceMediaType(stream, i, &type)))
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
                bestW = w;
                bestH = h;
                bestNum = num > 0 ? num : 30;
                bestDen = den > 0 ? den : 1;
            }
        }

        if (best == nullptr || FAILED(captureSource->SetCurrentDeviceMediaType(stream, best.Get())))
            return {};

        width = bestW;
        height = bestH;
        rateNum = bestNum;
        rateDen = bestDen;
        return subtypeName(bestSubtype);
    }

    /** Waits for one engine event. An engine error event, a timeout or (when honourExit)
        a thread exit request ends the wait with a failure code. Every wait is bounded so the
        thread always exits well inside stopThread's timeout: JUCE kills a thread that does
        not, even in the middle of a Media Foundation call. */
    HRESULT waitForEvent(const GUID& wanted, int timeoutMs, bool honourExit)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        for (;;)
        {
            {
                const std::lock_guard<std::mutex> sl(mailbox->mutex);
                for (auto it = mailbox->events.begin(); it != mailbox->events.end(); ++it)
                {
                    if (it->type == wanted || it->type == MF_CAPTURE_ENGINE_ERROR)
                    {
                        const auto status = it->type == wanted ? it->status
                                                               : (FAILED(it->status) ? it->status : E_FAIL);
                        mailbox->events.erase(it);
                        return status;
                    }
                }
            }

            if (honourExit && threadShouldExit())
                return E_ABORT;
            if (juce::Time::getMillisecondCounter() >= deadline)
                return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            wait(20);
        }
    }

    /** Returns false when the engine reported an error and the camera was closed. */
    bool handleEngineEvents()
    {
        std::deque<EngineMailbox::Event> events;
        {
            const std::lock_guard<std::mutex> sl(mailbox->mutex);
            events.swap(mailbox->events);
        }

        for (auto& e : events)
        {
            if (e.type == MF_CAPTURE_ENGINE_ERROR || FAILED(e.status))
            {
                const auto msg = "Camera stopped (" + hr2s(FAILED(e.status) ? e.status : E_FAIL) + ")";
                finalizeActive(msg);
                closeCamera();
                setError(msg);
                return false;
            }
        }
        return true;
    }

    void handleFrames()
    {
        std::deque<EngineMailbox::Frame> frames;
        {
            const std::lock_guard<std::mutex> sl(mailbox->mutex);
            frames.swap(mailbox->frames);
        }

        for (auto& f : frames)
        {
            if (previewWanted.load())
                makePreview(f.sample.Get());

            LONGLONG timestamp = 0;
            if (writer != nullptr && SUCCEEDED(f.sample->GetSampleTime(&timestamp)))
                writeFrame(f.sample.Get(), timestamp, f.arrivalTicks);
        }
    }

    void closeCamera()
    {
        const bool wasOpen = source != nullptr || engine != nullptr;
        if (wasOpen)
            SessionLog::write("camera: closing");

        if (engine != nullptr && previewing)
        {
            engine->StopPreview();
            waitForEvent(MF_CAPTURE_ENGINE_PREVIEW_STOPPED, 3000, false);
        }
        previewing = false;

        // Frames hold the engine's GPU textures: release them before the engine.
        if (mailbox != nullptr)
        {
            const std::lock_guard<std::mutex> sl(mailbox->mutex);
            mailbox->owner = nullptr;
            mailbox->frames.clear();
            mailbox->events.clear();
        }

        engine.Reset();
        callback.Reset();
        mailbox.reset();
        frameType.Reset();

        if (source != nullptr)
            source->Shutdown();
        source.Reset();

        deviceManager.Reset();
        d3dDevice.Reset();
        width = height = 0;

        if (wasOpen)
            SessionLog::write("camera: closed");

        const juce::ScopedLock sl(lock);
        openName = {};
        formatText = {};
    }

    //==========================================================================
    void makePreview(IMFSample* sample)
    {
        if (width == 0 || height == 0)
            return;

        if ((UINT64) width * height > previewPixelsFullRate)
        {
            const auto now = juce::Time::getMillisecondCounter();
            if (now - lastPreviewMs < previewIntervalAboveFullRateMs)
                return;
            lastPreviewMs = now;
        }

        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(sample->GetBufferByIndex(0, &buffer)))
            return;

        // A 2D buffer (GPU texture or system memory) gives the real pitch. Locking a GPU
        // texture copies it to system memory.
        ComPtr<IMF2DBuffer2> buffer2d;
        BYTE* scan0 = nullptr;
        BYTE* start = nullptr;
        LONG pitch = 0;
        DWORD length = 0;
        if (SUCCEEDED(buffer.As(&buffer2d))
            && SUCCEEDED(buffer2d->Lock2DSize(MF2DBuffer_LockFlags_Read, &scan0, &pitch, &start, &length)))
        {
            if (pitch > 0 && scan0 >= start)
                convertNV12(scan0, (size_t) pitch, (size_t) length - (size_t) (scan0 - start));
            buffer2d->Unlock2D();
            return;
        }

        ComPtr<IMFMediaBuffer> contiguous;
        if (FAILED(sample->ConvertToContiguousBuffer(&contiguous)))
            return;

        BYTE* data = nullptr;
        DWORD maxLength = 0;
        if (SUCCEEDED(contiguous->Lock(&data, &maxLength, &length)))
        {
            convertNV12(data, (size_t) width, (size_t) length);
            contiguous->Unlock();
        }
    }

    /** NV12 is a Y plane of `pitch` bytes per row, then an interleaved UV plane of half the
        rows. The Y plane can have padding rows, found from the length. Reads nothing past
        `length`. */
    void convertNV12(const BYTE* data, size_t pitch, size_t length)
    {
        if (pitch < width)
            return;

        const auto planeRows = length * 2 / (pitch * 3);
        if (planeRows < height || (planeRows + height / 2) * pitch > length)
            return;

        const auto step = (int) std::ceil((double) width / previewMaxWidth);
        const auto pw = (int) width / step;
        const auto ph = (int) height / step;
        juce::Image img(juce::Image::ARGB, pw, ph, false, juce::SoftwareImageType());

        {
            const juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
            const BYTE* uvPlane = data + planeRows * pitch;

            for (int y = 0; y < ph; ++y)
            {
                const auto sy = (size_t) (y * step);
                const BYTE* yRow = data + sy * pitch;
                const BYTE* uvRow = uvPlane + (sy / 2) * pitch;
                auto* dest = bd.getLinePointer(y);

                for (int x = 0; x < pw; ++x)
                {
                    const auto sx = (size_t) (x * step);
                    const int c = (int) yRow[sx] - 16;
                    const int d = (int) uvRow[sx & ~(size_t) 1] - 128;
                    const int e = (int) uvRow[(sx & ~(size_t) 1) + 1] - 128;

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

    //==========================================================================
    bool createWriter(const juce::File& file, bool hardware, juce::String& failure)
    {
        writer.Reset();

        ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(&attrs, 3);
        attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, hardware ? TRUE : FALSE);
        // Live capture: never let the writer hold back the camera.
        attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        // The hardware encoder reads the engine's GPU textures directly. The software one
        // gets them copied to system memory by the buffer's Lock.
        if (hardware && deviceManager != nullptr)
            attrs->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, deviceManager.Get());

        auto hr = MFCreateSinkWriterFromURL(file.getFullPathName().toWideCharPointer(), nullptr, attrs.Get(), &writer);
        if (FAILED(hr))
        {
            failure = "cannot create " + file.getFileName() + " (" + hr2s(hr) + ")";
            return false;
        }

        const auto bpp = bitsPerPixelFor[juce::jlimit(0, 2, quality.load())];
        const auto bitrate = (UINT32) juce::jlimit(2.0e6, 100.0e6, width * (double) height * fps() * bpp);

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

        ComPtr<IMFMediaType> inType;
        MFCreateMediaType(&inType);
        frameType->CopyAllItems(inType.Get());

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
        if (createWriter(active->file, true, failure))
        {
            SessionLog::write("camera: encoding " + active->file.getFileName() + " (hardware H.264)");
        }
        else
        {
            SessionLog::write("camera: hardware H.264 refused (" + failure + "), trying software");
            active->file.deleteFile();
            if (createWriter(active->file, false, failure))
            {
                SessionLog::write("camera: encoding " + active->file.getFileName() + " (software H.264)");
            }
            else
            {
                SessionLog::write("camera: no encoder: " + failure);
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

        SessionLog::write("camera: finalizing " + active->file.getFileName() + ", " + juce::String(active->framesWritten) + " frames"
                          + (reason.isNotEmpty() ? " (" + reason + ")" : juce::String()));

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
        SessionLog::write("camera: finalized " + active->file.getFileName() + (failure.isNotEmpty() ? ", " + failure : juce::String()));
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

void VideoCapture::setQuality(Quality q) noexcept
{
    impl->quality.store((int) q);
}

juce::StringArray VideoCapture::describeDevices()
{
    const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto mf = MFStartup(MF_VERSION);

    juce::StringArray lines;
    {
        DeviceList list;   // enumerates only: no device is activated
        for (UINT32 i = 0; i < list.count; ++i)
            lines.add(list.name(i) + "  " + list.symbolicLink(i));
    }

    if (SUCCEEDED(mf))  MFShutdown();
    if (SUCCEEDED(com)) CoUninitialize();
    return lines;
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
// Other platforms (macOS for now): no capture yet. The editor shows getError() where the
// preview would be, and every take closes at once with an error, so the take's .log and the
// status pill say the take has no video. The WAV is still recorded.
static const char* const noVideoHere = "No video on this platform yet: DAWCam records audio only (WAV)";

struct VideoCapture::Impl {};

VideoCapture::VideoCapture() : impl(std::make_unique<Impl>()) {}
VideoCapture::~VideoCapture() = default;
juce::StringArray VideoCapture::getDeviceNames() const { return {}; }
juce::StringArray VideoCapture::describeDevices() { return {}; }
void VideoCapture::setQuality(Quality) noexcept {}
void VideoCapture::refreshDevices() {}
void VideoCapture::open(const juce::String&) {}
void VideoCapture::close() {}
bool VideoCapture::isOpen() const { return false; }
juce::String VideoCapture::getOpenDeviceName() const { return {}; }
juce::String VideoCapture::getFormatDescription() const { return {}; }
juce::String VideoCapture::getError() const { return noVideoHere; }
void VideoCapture::setPreviewWanted(bool) noexcept {}
juce::Image VideoCapture::getPreview(int& serial) const { serial = 0; return {}; }

void VideoCapture::startRecording(std::shared_ptr<VideoTake> take)
{
    take->error = noVideoHere;
    take->closed.store(true);
}

void VideoCapture::stopRecording(std::shared_ptr<VideoTake>) {}

#endif
