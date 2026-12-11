// LiveCamTests: drives AudioCapture, Recorder and VideoCapture without a host.
//
// A fake audio thread pushes 10 ms blocks of a ramp signal (sample index mod 1000, divided
// by 1000) with a fake transport. The checks read the files back: a WAV is good when every
// sample follows the one before it, which proves no block was lost, repeated or reordered.
//
// Usage: LiveCamTests [output folder] [--no-video]

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioCapture.h"
#include "Muxer.h"
#include "Recorder.h"
#include "TakeFiles.h"
#include "VideoCapture.h"

#include <thread>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mfapi.h>
 #include <mfidl.h>
 #include <mfreadwrite.h>
 #include <wrl/client.h>
#endif

namespace
{
    int failures = 0;

    void check(bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  PASS  " : "  FAIL  ") << what << std::endl;
        if (! ok)
            ++failures;
    }

    constexpr double rate = 48000.0;
    constexpr int block = 480;  // 10 ms

    struct FakeHost
    {
        AudioCapture& capture;
        Recorder& recorder;

        std::atomic<bool> running { true };
        std::atomic<bool> playing { false }, recording { false }, hasPlayHead { true };
        std::atomic<juce::int64> index { 0 };
        std::thread thread;

        FakeHost(AudioCapture& c, Recorder& r) : capture(c), recorder(r)
        {
            thread = std::thread([this] { run(); });
        }

        ~FakeHost()
        {
            running = false;
            thread.join();
        }

        void run()
        {
            juce::AudioBuffer<float> buffer(2, block);
            auto next = std::chrono::steady_clock::now();

            while (running)
            {
                for (int i = 0; i < block; ++i)
                {
                    const auto v = (float) ((index + i) % 1000) / 1000.0f;
                    buffer.setSample(0, i, v);
                    buffer.setSample(1, i, -v);
                }

                recorder.setTransport(hasPlayHead, playing, recording);
                capture.push(buffer.getArrayOfReadPointers(), 2, block, index.load());
                index += block;

                next += std::chrono::milliseconds(10);
                std::this_thread::sleep_until(next);
            }
        }
    };

    void hold(int ms) { juce::Thread::sleep(ms); }

    juce::Array<juce::File> files(const juce::File& folder, const juce::String& pattern)
    {
        auto list = folder.findChildFiles(juce::File::findFiles, false, pattern);
        list.sort();
        return list;
    }

    /** Returns the length in seconds, or -1 if the file is not a continuous ramp. */
    double checkRampWav(const juce::File& file, juce::String& detail)
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
        if (reader == nullptr)
        {
            detail = "unreadable";
            return -1.0;
        }

        detail = juce::String(reader->sampleRate) + " Hz, " + juce::String(reader->numChannels) + " ch, "
               + juce::String(reader->bitsPerSample) + " bit" + (reader->usesFloatingPointData ? " float" : " int");

        if (reader->sampleRate != rate || reader->numChannels != 2 || reader->bitsPerSample != 32 || ! reader->usesFloatingPointData)
            return -1.0;

        juce::AudioBuffer<float> data(2, (int) reader->lengthInSamples);
        reader->read(&data, 0, (int) reader->lengthInSamples, 0, true, true);

        for (int i = 1; i < data.getNumSamples(); ++i)
        {
            const auto prev = juce::roundToInt(data.getSample(0, i - 1) * 1000.0f);
            const auto expected = (float) ((prev + 1) % 1000) / 1000.0f;
            if (data.getSample(0, i) != expected || data.getSample(1, i) != -expected)
            {
                detail << ", break at sample " << i;
                return -1.0;
            }
        }

        return (double) reader->lengthInSamples / reader->sampleRate;
    }

    void waitIdle(Recorder& recorder)
    {
        for (int i = 0; i < 500; ++i)
        {
            const auto s = recorder.getStatus();
            if (! s.recording && s.message != "Saving...")
                return;
            hold(10);
        }
    }

    //==========================================================================
    void testAudioTakes(const juce::File& folder)
    {
        std::cout << "Audio takes, AutoRec, blips and quick restart (no video)" << std::endl;

        AudioCapture capture;
        capture.prepare(rate, 2);
        Recorder recorder(capture, nullptr);
        recorder.setFolder(folder);
        recorder.setAutoRec(true);
        recorder.setFollow(Recorder::Follow::record);

        {
            // Editor closed: neither the transport nor Rec starts a take.
            FakeHost host(capture, recorder);
            host.playing = true;
            host.recording = true;
            recorder.setManual(true);
            hold(500);
            check(! recorder.getStatus().recording, "nothing records while the editor is closed");
            recorder.setManual(false);
            host.playing = false;
            host.recording = false;
            hold(100);
        }

        recorder.setEditorOpen(true);

        {
            FakeHost host(capture, recorder);

            host.playing = true;            // playing without record: no take
            hold(500);
            check(! recorder.getStatus().recording, "Follow Record ignores plain Play");

            host.recording = true;          // take 1, 2 s
            hold(2000);
            check(recorder.getStatus().recording && recorder.getStatus().automatic, "host Record starts an AutoRec take");
            host.recording = false;
            host.playing = false;
            hold(500);
            waitIdle(recorder);
            check(recorder.getStatus().message.startsWith("Saved livecam_"), "take 1 saved: " + recorder.getStatus().message);

            host.playing = true;            // blip, 0.3 s
            host.recording = true;
            hold(300);
            host.playing = false;
            host.recording = false;
            hold(300);
            waitIdle(recorder);
            check(recorder.getStatus().message.startsWith("Dropped a"), "0.3 s blip dropped: " + recorder.getStatus().message);

            host.playing = true;            // take 2 and 3, 1.5 s each with a 30 ms stop between
            host.recording = true;
            hold(1500);
            host.recording = false;
            hold(30);
            host.recording = true;
            hold(1500);
            host.recording = false;
            host.playing = false;
            hold(300);
            waitIdle(recorder);

            recorder.setAutoRec(false);     // manual take without any transport, 1.2 s
            host.hasPlayHead = false;
            recorder.setManual(true);
            hold(1200);
            recorder.setManual(false);
            hold(200);
            waitIdle(recorder);
        }

        const auto wavs = files(folder, "*.wav");
        const auto txts = files(folder, "*.txt");
        check(wavs.size() == 4, "4 WAV files kept (2.0, 1.5, 1.5, 1.2 s), found " + juce::String(wavs.size()));
        check(txts.size() == wavs.size(), "one sidecar per WAV");

        const double expected[] = { 2.0, 1.5, 1.5, 1.2 };
        for (int i = 0; i < wavs.size(); ++i)
        {
            juce::String detail;
            const auto seconds = checkRampWav(wavs[i], detail);
            const auto target = i < 4 ? expected[i] : 0.0;
            check(seconds > 0.0 && std::abs(seconds - target) < 0.15,
                  wavs[i].getFileName() + ": " + detail + ", " + juce::String(seconds, 3) + " s, continuous ramp");
        }

        if (txts.size() > 0)
            std::cout << "  sidecar " << txts[0].getFileName() << ":\n" << txts[0].loadFileAsString() << std::endl;
    }

    //==========================================================================
#if JUCE_WINDOWS
    /** Opens an MP4 with Media Foundation and counts its frames. */
    juce::String probeMp4(const juce::File& file, int& frames)
    {
        using Microsoft::WRL::ComPtr;
        frames = 0;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        MFStartup(MF_VERSION);

        juce::String result;
        ComPtr<IMFSourceReader> reader;
        if (SUCCEEDED(MFCreateSourceReaderFromURL(file.getFullPathName().toWideCharPointer(), nullptr, &reader)))
        {
            ComPtr<IMFMediaType> type;
            reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type);
            GUID subtype {};
            UINT32 w = 0, h = 0;
            if (type != nullptr)
            {
                type->GetGUID(MF_MT_SUBTYPE, &subtype);
                MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h);
            }
            result << (subtype == MFVideoFormat_H264 ? "H.264 " : "not H.264 ") << (int) w << "x" << (int) h;

            LONGLONG first = -1, last = 0;
            for (;;)
            {
                DWORD stream = 0, flags = 0;
                LONGLONG ts = 0;
                ComPtr<IMFSample> sample;
                if (FAILED(reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &stream, &flags, &ts, &sample)))
                    break;
                if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                    break;
                if (sample != nullptr)
                {
                    ++frames;
                    if (first < 0) first = ts;
                    last = ts;
                }
            }
            result << ", timestamps " << juce::String((double) first / 1.0e7, 3) << " to " << juce::String((double) last / 1.0e7, 3) << " s";
        }
        else
        {
            result = "MF cannot open it";
        }

        MFShutdown();
        CoUninitialize();
        return result;
    }
#endif

    void testLiveSetFolder()
    {
        std::cout << "Live set folder from Live's Log.txt" << std::endl;
        const juce::String log =
            "x: info: Loading document \"C:\\Music\\Projects\\Song A\\Song A.als\"\n"
            "x: info: Loading document \"C:\\Music\\Projects\\Song B\\Song B - 02.als\"\n";
        auto f = TakeFiles::liveSetFolderFromLog(log);
        check(f.getFullPathName() == "C:\\Music\\Projects\\Song B", "last loaded set wins: " + f.getFullPathName());

        const juce::String tmpl = log + "x: info: Loading document \"C:\\Music\\Ableton\\Resources\\Builtin\\Templates\\DefaultLiveSet.als\"\n";
        check(TakeFiles::liveSetFolderFromLog(tmpl) == juce::File(), "a new set from the template has no folder");
        check(TakeFiles::liveSetFolderFromLog("nothing here") == juce::File(), "no load line, no folder");
    }

    void testClosedCamera()
    {
        std::cout << "A camera that was never opened fails takes at once" << std::endl;

        VideoCapture video;   // no thread, no camera
        check(! video.isOpen(), "not open after construction");
        auto take = std::make_shared<VideoTake>();
        video.startRecording(take);
        check(take->closed.load() && take->error == "camera closed", "take closed with 'camera closed'");
    }

    void testVideo(const juce::File& folder)
    {
        std::cout << "Camera capture to MP4 with audio, through the Recorder" << std::endl;

        AudioCapture capture;
        capture.prepare(rate, 2);
        VideoCapture video;
        video.setPreviewWanted(true);
        video.open({});

        for (int i = 0; i < 100 && video.getOpenDeviceName().isEmpty() && video.getError().isEmpty(); ++i)
            hold(100);

        std::cout << "  cameras: " << video.getDeviceNames().joinIntoString(", ") << std::endl;
        if (video.getOpenDeviceName().isEmpty())
        {
            check(false, "camera opened: " + video.getError());
            return;
        }
        check(true, "camera opened: " + video.getOpenDeviceName() + ", " + video.getFormatDescription());

        // Cameras need a moment to settle exposure, so measure the rate after a warm-up.
        auto measure = [&](const juce::String& label)
        {
            hold(2500);
            int before = 0, after = 0;
            video.getPreview(before);
            hold(2000);
            video.getPreview(after);
            const auto fps = (after - before) / 2.0;
            check(fps >= 10.0, label + " preview runs at " + juce::String(fps, 1) + " fps");
        };

        const auto firstCamera = video.getOpenDeviceName();
        for (auto& name : video.getDeviceNames())
        {
            if (name == firstCamera)
                continue;
            video.open(name);
            hold(300);
            for (int i = 0; i < 50 && video.getOpenDeviceName() != name && video.getError().isEmpty(); ++i)
                hold(100);
            std::cout << "  other camera: " << name << ": " << video.getFormatDescription() << " " << video.getError() << std::endl;
            if (video.getOpenDeviceName() == name)
                measure(name);
        }
        video.open(firstCamera);
        hold(300);
        for (int i = 0; i < 50 && video.getOpenDeviceName() != firstCamera; ++i)
            hold(100);
        measure(firstCamera);

        int serial = 0;
        const auto image = video.getPreview(serial);
        check(image.isValid(), "preview image " + juce::String(image.getWidth()) + "x" + juce::String(image.getHeight()));
        if (image.isValid())
        {
            juce::PNGImageFormat png;
            juce::FileOutputStream out(folder.getChildFile("preview.png"));
            png.writeImageToStream(image, out);
        }

        Recorder recorder(capture, &video);
        recorder.setFolder(folder);
        recorder.setAutoRec(false);
        recorder.setEditorOpen(true);

        {
            FakeHost host(capture, recorder);
            recorder.setManual(true);
            hold(4000);
            recorder.setManual(false);
            hold(200);
            waitIdle(recorder);
            check(recorder.getStatus().message.startsWith("Saved") && ! recorder.getStatus().isError,
                  "take saved: " + recorder.getStatus().message);

            // Quick restart with video: both takes must survive.
            recorder.setManual(true);
            hold(2000);
            recorder.setManual(false);
            hold(30);
            recorder.setManual(true);
            hold(2000);
            recorder.setManual(false);
            hold(200);
            waitIdle(recorder);
            check(! recorder.getStatus().isError, "last take clean: " + recorder.getStatus().message);
        }

        const auto mp4s = files(folder, "*.mp4");
        check(mp4s.size() == 3, "3 MP4 files (4 s, 2 s, 2 s), found " + juce::String(mp4s.size()));

        for (auto& f : mp4s)
        {
            int frames = 0;
           #if JUCE_WINDOWS
            const auto info = probeMp4(f, frames);
           #else
            const juce::String info = "not probed";
           #endif
            check(frames > 0, f.getFileName() + ": " + info + ", " + juce::String(frames) + " frames, "
                                  + juce::String(f.getSize() / 1024) + " KiB");

            const auto wav = f.withFileExtension("wav");
            juce::String detail;
            const auto seconds = checkRampWav(wav, detail);
            check(seconds > 1.0, wav.getFileName() + ": " + detail + ", " + juce::String(seconds, 3) + " s, continuous ramp");
        }

        for (auto& t : files(folder, "*.txt"))
            std::cout << "  sidecar " << t.getFileName() << ":\n" << t.loadFileAsString() << std::endl;
    }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;

    // LiveCamTests --mux <video.mp4> <take.wav> <video_minus_audio_seconds> <out.mp4>
    // Muxes existing files; touches no camera.
    if (argc == 6 && juce::String(argv[1]) == "--mux")
    {
        const auto r = Muxer::mux(juce::File(argv[2]), juce::File(argv[3]), juce::String(argv[4]).getDoubleValue(),
                                  juce::File(argv[5]), nullptr);
        std::cout << (r.ok ? "MUX OK: " + r.description : "MUX FAILED: " + r.error) << std::endl;
        return r.ok ? 0 : 1;
    }

    auto root = argc > 1 && juce::String(argv[1]) != "--no-video"
                  ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                  : juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("LiveCamTests");
    bool withVideo = true;
    for (int i = 1; i < argc; ++i)
        if (juce::String(argv[i]) == "--no-video")
            withVideo = false;

    root.deleteRecursively();
    const auto audioFolder = root.getChildFile("audio");
    const auto videoFolder = root.getChildFile("video");
    audioFolder.createDirectory();
    videoFolder.createDirectory();
    std::cout << "Output: " << root.getFullPathName() << std::endl;

    testLiveSetFolder();
    testClosedCamera();
    testAudioTakes(audioFolder);
    if (withVideo)
        testVideo(videoFolder);

    std::cout << (failures == 0 ? "ALL PASSED" : juce::String(failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
