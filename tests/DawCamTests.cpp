// DawCamTests: drives AudioCapture, Recorder and VideoCapture without a host.
//
// A fake audio thread pushes 10 ms blocks of a ramp signal (sample index mod 1000, divided
// by 1000) with a fake transport. The checks read the files back: a WAV is good when every
// sample follows the one before it, which proves no block was lost, repeated or reordered.
//
// Usage: DawCamTests [output folder] [--no-video]
//        DawCamTests --list-cameras   (enumerates only, opens no camera)
//        DawCamTests --mux <video.mp4> <take.wav> <offset_s> <out.mp4> [alac]

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioCapture.h"
#include "Muxer.h"
#include "Recorder.h"
#include "TakeFiles.h"
#include "VideoCapture.h"
#include "Edit/AudioAlign.h"
#include "Edit/EditModel.h"
#include "Edit/EditRender.h"
#include "Edit/MediaIO.h"
#include "Edit/TakeLibrary.h"

#include <thread>
#include <vector>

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

    /** The control thread can need most of a second to create a file on a busy CI runner. Without
        this wait the test runs ahead of it, and the hold joins two takes into one. */
    void waitRecording(Recorder& recorder)
    {
        for (int i = 0; i < 500 && ! recorder.getStatus().recording; ++i)
            hold(10);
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

        // Each kept take's length in seconds, bounded by the audio the fake host pushed. A busy CI
        // runner oversleeps, so the nominal hold times say nothing about the right length.
        struct Bounds { double least, most; };
        std::vector<Bounds> bounds;

        {
            FakeHost host(capture, recorder);

            const auto now = [&host] { return (double) host.index.load() / rate; };
            // At least from when it was seen recording to the stop request, with 0.25 s for a late
            // poll. At most what was pushed from the request to start until it was saved.
            const auto addBounds = [&](double asked, double seen, double stop, double hold)
            {
                bounds.push_back({ stop - seen + hold - 0.25, now() - asked + 0.02 });
            };

            host.playing = true;            // playing without record: no take
            hold(500);
            check(! recorder.getStatus().recording, "Follow Record ignores plain Play");

            auto start = now();
            host.recording = true;          // take 1, 2 s, plus the AutoRec stop hold
            waitRecording(recorder);
            auto seen = now();
            hold(2000);
            check(recorder.getStatus().recording && recorder.getStatus().automatic, "host Record starts an AutoRec take");
            auto stop = now();
            host.recording = false;
            host.playing = false;
            hold(500);
            waitIdle(recorder);
            addBounds(start, seen, stop, Recorder::autoRecStopHoldSeconds);
            check(recorder.getStatus().message.startsWith("Saved dawcam_"), "take 1 saved: " + recorder.getStatus().message);

            host.playing = true;            // blip, well under the 1 s limit
            host.recording = true;
            waitRecording(recorder);
            hold(100);
            host.playing = false;
            host.recording = false;
            hold(300);
            waitIdle(recorder);
            check(recorder.getStatus().message.startsWith("Dropped a"), "blip dropped: " + recorder.getStatus().message);

            start = now();
            host.playing = true;            // 1.5 s, a 30 ms stop, 1.5 s: the hold keeps it one take
            host.recording = true;
            waitRecording(recorder);
            seen = now();
            hold(1500);
            host.recording = false;
            hold(30);
            host.recording = true;
            hold(1500);
            stop = now();
            host.recording = false;
            host.playing = false;
            hold(300);
            waitIdle(recorder);
            addBounds(start, seen, stop, Recorder::autoRecStopHoldSeconds);

            recorder.setAutoRec(false);     // manual take without any transport, 1.2 s
            host.hasPlayHead = false;
            start = now();
            recorder.setManual(true);
            waitRecording(recorder);
            seen = now();
            hold(1200);
            stop = now();
            recorder.setManual(false);
            hold(200);
            waitIdle(recorder);
            addBounds(start, seen, stop, 0.0);
        }

        const auto wavs = files(folder, "*.wav");
        const auto logs = files(folder, "*.log");
        check(wavs.size() == 3, "3 WAV files kept (2.0 + hold, 3.03 + hold, 1.2 s), found " + juce::String(wavs.size()));
        check(logs.size() == wavs.size(), "one .log per WAV");

        for (int i = 0; i < wavs.size(); ++i)
        {
            juce::String detail;
            const auto seconds = checkRampWav(wavs[i], detail);
            check(seconds > 0.0, wavs[i].getFileName() + ": " + detail + ", continuous ramp");
            if (seconds > 0.0 && i < (int) bounds.size())
            {
                const auto b = bounds[(size_t) i];
                check(seconds >= b.least && seconds <= b.most,
                      wavs[i].getFileName() + ": " + juce::String(seconds, 3) + " s long, expected "
                          + juce::String(b.least, 3) + " to " + juce::String(b.most, 3) + " s");
            }
        }

        if (logs.size() > 0)
            std::cout << "  log " << logs[0].getFileName() << ":\n" << logs[0].loadFileAsString() << std::endl;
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

#if JUCE_WINDOWS
    //==========================================================================
    // Synthetic mux tests: no camera. A software-encoded H.264 clip that is black except one
    // white frame, and a WAV that is silent except one click at the matching moment. After
    // the mux, the flash and the click must line up.

    struct MediaFoundationScope
    {
        MediaFoundationScope()  { com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); mf = MFStartup(MF_VERSION); }
        ~MediaFoundationScope() { if (SUCCEEDED(mf)) MFShutdown(); if (SUCCEEDED(com)) CoUninitialize(); }
        HRESULT com, mf;
    };

    constexpr UINT32 synthWidth = 320, synthHeight = 240, synthFps = 30;

    /** Writes `frames` frames of 1/30 s, black except frame `flashFrame`, white. */
    juce::String writeSyntheticVideo(const juce::File& file, int frames, int flashFrame)
    {
        using Microsoft::WRL::ComPtr;
        file.deleteFile();

        ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(&attrs, 1);
        attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE);

        ComPtr<IMFSinkWriter> writer;
        auto hr = MFCreateSinkWriterFromURL(file.getFullPathName().toWideCharPointer(), nullptr, attrs.Get(), &writer);
        if (FAILED(hr)) return "cannot create the writer";

        ComPtr<IMFMediaType> outType, inType;
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, 1000000);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType.Get(), MF_MT_FRAME_SIZE, synthWidth, synthHeight);
        MFSetAttributeRatio(outType.Get(), MF_MT_FRAME_RATE, synthFps, 1);
        MFSetAttributeRatio(outType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);

        MFCreateMediaType(&inType);
        outType->CopyAllItems(inType.Get());
        inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        inType->DeleteItem(MF_MT_AVG_BITRATE);

        DWORD stream = 0;
        hr = writer->AddStream(outType.Get(), &stream);
        if (SUCCEEDED(hr)) hr = writer->SetInputMediaType(stream, inType.Get(), nullptr);
        if (SUCCEEDED(hr)) hr = writer->BeginWriting();
        if (FAILED(hr)) return "the H.264 encoder refused the clip";

        const DWORD ySize = synthWidth * synthHeight, bytes = ySize * 3 / 2;
        for (int i = 0; i < frames; ++i)
        {
            ComPtr<IMFMediaBuffer> buffer;
            MFCreateMemoryBuffer(bytes, &buffer);
            BYTE* data = nullptr;
            buffer->Lock(&data, nullptr, nullptr);
            std::memset(data, i == flashFrame ? 235 : 16, ySize);
            std::memset(data + ySize, 128, bytes - ySize);
            buffer->Unlock();
            buffer->SetCurrentLength(bytes);

            ComPtr<IMFSample> sample;
            MFCreateSample(&sample);
            sample->AddBuffer(buffer.Get());
            sample->SetSampleTime((LONGLONG) i * 10000000 / synthFps);
            sample->SetSampleDuration(10000000 / synthFps);
            if (FAILED(writer->WriteSample(stream, sample.Get())))
                return "writing frame " + juce::String(i) + " failed";
        }

        return SUCCEEDED(writer->Finalize()) ? juce::String() : juce::String("finalize failed");
    }

    /** A float WAV, silent except a 5 ms 1 kHz burst starting at clickAt seconds. */
    bool writeSyntheticWav(const juce::File& file, double sampleRate, double seconds, double clickAt)
    {
        file.deleteFile();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(new juce::FileOutputStream(file),
                                                                               sampleRate, 2, 32, {}, 0));
        if (writer == nullptr)
            return false;

        juce::AudioBuffer<float> data(2, (int) (seconds * sampleRate));
        data.clear();
        const auto start = (int) std::llround(clickAt * sampleRate);
        for (int i = 0; i < (int) (0.005 * sampleRate) && start + i < data.getNumSamples(); ++i)
            for (int ch = 0; ch < 2; ++ch)
                data.setSample(ch, start + i, 0.8f * (float) std::sin(juce::MathConstants<double>::twoPi * 1000.0 * i / sampleRate));

        return writer->writeFromAudioSampleBuffer(data, 0, data.getNumSamples());
    }

    struct MuxProbe
    {
        bool hasVideo = false;
        GUID audioSubtype {};
        std::vector<float> audio;      // decoded, interleaved
        double audioStart = -1.0;      // time of the first decoded audio sample
        UINT32 audioRate = 0, audioChannels = 0;
        double duration = -1.0;   // container
        double flashAt = -1.0;    // first bright video frame
        double clickAt = -1.0;    // first loud audio sample
        double audioEnd = -1.0;   // end of the last audio sample
    };

    /** Decodes both streams of an MP4. */
    MuxProbe probeMux(const juce::File& file)
    {
        using Microsoft::WRL::ComPtr;
        MuxProbe p;

        ComPtr<IMFSourceReader> reader;
        if (FAILED(MFCreateSourceReaderFromURL(file.getFullPathName().toWideCharPointer(), nullptr, &reader)))
            return p;

        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(reader->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &var)))
            p.duration = (double) var.uhVal.QuadPart / 1.0e7;
        PropVariantClear(&var);

        ComPtr<IMFMediaType> native;
        GUID subtype {};
        if (SUCCEEDED(reader->GetNativeMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &native)))
            p.hasVideo = SUCCEEDED(native->GetGUID(MF_MT_SUBTYPE, &subtype)) && subtype == MFVideoFormat_H264;
        native.Reset();
        if (SUCCEEDED(reader->GetNativeMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &native)))
            native->GetGUID(MF_MT_SUBTYPE, &p.audioSubtype);

        ComPtr<IMFMediaType> nv12, pcm;
        MFCreateMediaType(&nv12);
        nv12->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        nv12->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, nv12.Get());

        MFCreateMediaType(&pcm);
        pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, pcm.Get());

        UINT32 rateOut = 0, channels = 0;
        ComPtr<IMFMediaType> audioType;
        if (SUCCEEDED(reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, &audioType)))
        {
            audioType->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rateOut);
            audioType->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
        }
        p.audioRate = rateOut;
        p.audioChannels = channels;

        for (auto streamId : { (DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, (DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM })
        {
            for (;;)
            {
                DWORD actual = 0, flags = 0;
                LONGLONG ts = 0;
                ComPtr<IMFSample> sample;
                if (FAILED(reader->ReadSample(streamId, 0, &actual, &flags, &ts, &sample))
                    || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                    break;
                if (sample == nullptr)
                    continue;

                ComPtr<IMFMediaBuffer> buffer;
                sample->ConvertToContiguousBuffer(&buffer);
                BYTE* data = nullptr;
                DWORD length = 0;
                if (buffer == nullptr || FAILED(buffer->Lock(&data, nullptr, &length)))
                    continue;

                const auto t = (double) ts / 1.0e7;
                if (streamId == (DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM)
                {
                    // The centre pixel of the Y plane (pitch is the width for this size).
                    const auto centre = (size_t) (synthHeight / 2) * synthWidth + synthWidth / 2;
                    if (p.flashAt < 0.0 && length > centre && data[centre] > 128)
                        p.flashAt = t;
                }
                else if (rateOut > 0 && channels > 0)
                {
                    const auto* f = reinterpret_cast<const float*>(data);
                    const auto count = (size_t) length / sizeof(float);
                    if (p.audioStart < 0.0)
                        p.audioStart = t;
                    p.audio.insert(p.audio.end(), f, f + count);
                    for (size_t i = 0; p.clickAt < 0.0 && i < count; ++i)
                        if (std::abs(f[i]) > 0.3f)
                            p.clickAt = t + (double) (i / channels) / rateOut;
                    p.audioEnd = t + (double) (count / channels) / rateOut;
                }
                buffer->Unlock();
            }
        }
        return p;
    }

    void testSyntheticMux(const juce::File& folder)
    {
        std::cout << "Mux of synthetic H.264 and WAV (no camera): streams, durations, A/V sync" << std::endl;
        MediaFoundationScope mf;

        const auto video = folder.getChildFile("synthetic_video.mp4");
        const auto videoSeconds = 3.0;
        const auto flashFrame = 30;   // video time 1.0 s
        const auto flashTime = flashFrame / (double) synthFps;
        const auto made = writeSyntheticVideo(video, (int) (videoSeconds * synthFps), flashFrame);
        check(made.isEmpty() && video.existsAsFile(), "synthetic H.264 clip written " + made);
        if (! made.isEmpty())
            return;

        // offset = video start minus audio start. Video time T is WAV time T + offset.
        using Codec = Muxer::AudioCodec;
        struct Case { Codec codec; double rate; double offset; };
        std::vector<Case> cases;
        for (const auto codec : { Codec::aac, Codec::alac })
            for (const auto wavRate : { 48000.0, 44100.0 })
                for (const auto offset : { 0.5, 0.0, -0.5 })
                    cases.push_back({ codec, wavRate, offset });
        cases.push_back({ Codec::alac, 96000.0, 0.5 });   // ALAC takes any rate

        for (const auto& c : cases)
        {
            const auto alac = c.codec == Codec::alac;
            const auto offset = c.offset;
            const auto wavRate = c.rate;
            const auto tag = juce::String(alac ? "alac_" : "aac_") + juce::String((int) wavRate) + "_" + juce::String(offset, 1);
            const auto label = juce::String(alac ? "ALAC " : "AAC ") + juce::String(wavRate / 1000.0, 1)
                             + " kHz, offset " + juce::String(offset, 1) + " s";
            const auto wavSeconds = 3.5;
            const auto wav = folder.getChildFile("synthetic_" + tag + ".wav");
            const auto out = folder.getChildFile("synthetic_" + tag + ".mp4");
            writeSyntheticWav(wav, wavRate, wavSeconds, flashTime + offset);

            const auto r = Muxer::mux(video, wav, offset, out, c.codec, nullptr);
            check(r.ok, label + ": mux " + (r.ok ? r.description : r.error));
            if (! r.ok)
                continue;

            const auto p = probeMux(out);
            // The MP4 source reports ALAC by its FourCC 'alac', not as WAVE_FORMAT_ALAC.
            const auto alacFound = p.audioSubtype == MFAudioFormat_ALAC || p.audioSubtype.Data1 == 0x616c6163;
            check(p.hasVideo && (alac ? alacFound : p.audioSubtype == MFAudioFormat_AAC),
                  label + ": H.264 and " + (alac ? "ALAC" : "AAC") + " streams present (audio subtype 0x"
                      + juce::String::toHexString((juce::int64) p.audioSubtype.Data1) + ")");

            if (alac)
            {
                // Lossless: every decoded sample equals the WAV sample at 24-bit, at the
                // position the offset says. One step of 24-bit is 1.2e-7.
                juce::WavAudioFormat format;
                std::unique_ptr<juce::AudioFormatReader> in(format.createReaderFor(new juce::FileInputStream(wav), true));
                juce::AudioBuffer<float> src(2, (int) in->lengthInSamples);
                in->read(&src, 0, src.getNumSamples(), 0, true, true);

                double worst = 0.0;
                const auto frames = p.audioChannels > 0 ? p.audio.size() / p.audioChannels : 0;
                const auto skip = (juce::int64) std::llround((offset + p.audioStart) * wavRate);
                for (size_t k = 0; k < frames; ++k)
                    for (UINT32 ch = 0; ch < p.audioChannels; ++ch)
                    {
                        const auto i = (juce::int64) k + skip;
                        const auto expected = i >= 0 && i < src.getNumSamples()
                                                ? std::lround((double) src.getSample((int) ch, (int) i) * 8388607.0) / 8388607.0 : 0.0;
                        worst = juce::jmax(worst, std::abs((double) p.audio[k * p.audioChannels + ch] - expected));
                    }
                check(frames > 0 && worst < 2.5e-7, label + ": decoded audio bit-exact at 24-bit (worst error "
                                                     + juce::String(worst, 9) + " over " + juce::String((int) frames) + " frames)");
            }
            check(p.flashAt >= 0.0 && std::abs(p.flashAt - flashTime) < 0.001,
                  label + ": flash at " + juce::String(p.flashAt, 3) + " s, expected " + juce::String(flashTime, 3));

            // Video at 30 fps quantizes to 33 ms; AAC adds a little. 40 ms is under one frame
            // plus the codec's slack, and far under the 0.5 s offsets being tested.
            const auto skew = p.clickAt - p.flashAt;
            check(p.clickAt >= 0.0 && std::abs(skew) < 0.040,
                  label + ": click at " + juce::String(p.clickAt, 3) + " s, A/V skew " + juce::String(skew * 1000.0, 1) + " ms");

            const auto expectedAudio = wavSeconds - offset;
            check(std::abs(p.audioEnd - expectedAudio) < 0.1,
                  label + ": audio ends at " + juce::String(p.audioEnd, 3) + " s, expected " + juce::String(expectedAudio, 3));
            check(p.duration > videoSeconds - 0.1, label + ": container duration " + juce::String(p.duration, 3) + " s");
        }

        // AAC cannot take 96 kHz: the mux must fail cleanly and leave no output.
        {
            const auto wav = folder.getChildFile("synthetic_96k.wav");
            const auto out = folder.getChildFile("synthetic_96k.mp4");
            writeSyntheticWav(wav, 96000.0, 1.0, 0.5);
            const auto r = Muxer::mux(video, wav, 0.0, out, Muxer::AudioCodec::aac, nullptr);
            check(! r.ok && ! out.exists() && video.existsAsFile(), "AAC refuses 96 kHz, no output, input kept: " + r.error);
        }

        // An abort mid-way deletes the partial output and keeps the inputs.
        {
            const auto wav = folder.getChildFile("synthetic_aac_48000_0.0.wav");
            const auto out = folder.getChildFile("synthetic_abort.mp4");
            int polls = 0;
            const auto r = Muxer::mux(video, wav, 0.0, out, Muxer::AudioCodec::aac, [&polls] { return ++polls > 10; });
            check(! r.ok && ! out.exists() && video.existsAsFile() && wav.existsAsFile(),
                  "abort removes the partial MP4, keeps inputs: " + r.error);
        }
    }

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
        check(TakeFiles::liveSetFromLog(log).getFileNameWithoutExtension() == "Song B - 02", "set name from the log");
        check(TakeFiles::liveSetFromLog(tmpl) == juce::File(), "a template has no set name");
    }

    void testTakeNames()
    {
        std::cout << "Take names from the set name" << std::endl;
        auto name = [](const juce::String& title) { return TakeFiles::setNameFromWindowTitle(title); };

        // Seen in Live 12.4 on 2026-12-12; the other hosts' formats are not verified.
        check(name("Piano* - Ableton Live 12 Suite") == "Piano", "Live, unsaved: " + name("Piano* - Ableton Live 12 Suite"));
        check(name("My Project - Night - 06 - Ableton Live 12 Suite") == "My Project - Night - 06",
              "Live, a name with dashes kept whole");
        check(name("Untitled* - Ableton Live 12 Suite").isEmpty(), "Live, untitled: no name");
        check(name("Jam [C:\\Music\\Jam\\Jam.rpp] - REAPER v7.22") == "Jam", "REAPER, path dropped: " + name("Jam [C:\\Music\\Jam\\Jam.rpp] - REAPER v7.22"));
        check(name("Cubase Pro Project - Night Set") == "Night Set", "Cubase, host first");
        check(name("Some Window").isEmpty(), "an unknown window: no name");
        check(name("").isEmpty(), "no title: no name");

        const juce::Time t(2026, 11, 12, 21, 45, 0);   // month is 0-based: 12 December
        check(TakeFiles::baseNameFor(t) == "dawcam_20261212_214500", "no set: " + TakeFiles::baseNameFor(t));
        check(TakeFiles::baseNameFor(t, "Piano") == "Piano_20261212_214500", "set name first: " + TakeFiles::baseNameFor(t, "Piano"));
        check(TakeFiles::baseNameFor(t, "A/B: take?") == "AB take_20261212_214500", "illegal characters removed: " + TakeFiles::baseNameFor(t, "A/B: take?"));
        check(TakeFiles::baseNameFor(t, " ... ") == "dawcam_20261212_214500", "only dots: the default name");
        check(TakeFiles::baseNameFor(t, juce::String::repeatedString("x", 100)).length() == 60 + 16, "long names cut to 60");
    }
#endif

    void testEditModel()
    {
        std::cout << "Take editor: titles, fades, log offset" << std::endl;
        auto title = [](const char* name) { return Edit::titleFromTakeName(juce::File::getCurrentWorkingDirectory().getChildFile(name)); };
        check(title("Piano_20261212_214500.mp4") == "Piano", "set name from the file name");
        check(title("Night Drive - Light_20261212_214500_2.mp4") == "Night Drive - Light", "second take that second: " + title("Night Drive - Light_20261212_214500_2.mp4"));
        check(title("my_set_20261212_214500.mp4") == "my_set", "underscores in the set name kept");
        check(title("dawcam_20261212_214500.mp4").isEmpty(), "no set name: no title");
        check(title("holiday.mp4").isEmpty(), "not a take: no title");

        Edit::Settings s;   // 1 s fades, 4 s overlays at both ends
        const double d = 60.0;
        check(Edit::fadeLevel(s, 0.0, d) == 0.0f && Edit::fadeLevel(s, 0.5, d) == 0.5f && Edit::fadeLevel(s, 30.0, d) == 1.0f
              && Edit::fadeLevel(s, 59.75, d) == 0.25f, "fades: 0 at the ends, linear, 1 between");
        check(Edit::overlayOpacity(s, 0.2, d) == 0.0f, "intro title waits for half the fade in");
        check(Edit::overlayOpacity(s, 2.5, d) == 1.0f, "intro title shown");
        check(Edit::overlayOpacity(s, 30.0, d) == 0.0f, "no title in the middle");
        check(Edit::overlayOpacity(s, 57.0, d) == 1.0f, "outro title shown");
        s.atOutro = false;
        check(Edit::overlayOpacity(s, 57.0, d) == 0.0f, "outro off");
        s.fadeInSeconds = s.fadeOutSeconds = 0.0;
        check(Edit::fadeLevel(s, 0.0, d) == 1.0f, "no fade: full level at 0");

        double offset = 0.0;
        check(EditRender::offsetFromLog("x\nOffset: video_start_minus_audio_start_ms = 512.5\ny", offset) && std::abs(offset - 0.5125) < 1e-9,
              "offset from the take log: " + juce::String(offset, 4));
        check(EditRender::offsetFromLog("Offset: video_start_minus_audio_start_ms = -20.0", offset) && std::abs(offset + 0.02) < 1e-9, "negative offset");
        check(! EditRender::offsetFromLog("no offset here", offset), "no offset line");
    }

    void testAudioAlign()
    {
        std::cout << "Take editor: finding the take in another recording" << std::endl;
        const double sr = 48000.0;
        juce::Random random(42);
        // "The set rendered again": 40 s of noise bursts, the take is 20 s of it from 12.345 s.
        juce::AudioBuffer<float> other(2, (int) (40.0 * sr));
        for (int i = 0; i < other.getNumSamples(); ++i)
        {
            const auto envelope = (float) (0.5 + 0.5 * std::sin(i / sr * 7.0));
            const auto v = (random.nextFloat() * 2.0f - 1.0f) * envelope;
            other.setSample(0, i, v);
            other.setSample(1, i, v * 0.8f);
        }
        const auto from = (int) (12.345 * sr);
        juce::AudioBuffer<float> take(2, (int) (20.0 * sr));
        for (int ch = 0; ch < 2; ++ch)
            take.copyFrom(ch, 0, other, ch, from, take.getNumSamples());
        // The take went through other gear: quieter, a little noise.
        take.applyGain(0.5f);
        for (int i = 0; i < take.getNumSamples(); ++i)
            take.addSample(0, i, (random.nextFloat() - 0.5f) * 0.05f);

        auto m = AudioAlign::find(take, sr, other, rate);
        check(m.found && std::abs(m.seconds - 12.345) < 0.001 && m.correlation > 0.5,
              "found at " + juce::String(m.seconds, 4) + " s, correlation " + juce::String(m.correlation, 2));

        // The other recording starts after the take did: a negative offset.
        juce::AudioBuffer<float> late(2, (int) (30.0 * sr));
        for (int ch = 0; ch < 2; ++ch)
            late.copyFrom(ch, 0, other, ch, (int) (2.0 * sr), late.getNumSamples());
        juce::AudioBuffer<float> early(2, (int) (20.0 * sr));
        for (int ch = 0; ch < 2; ++ch)
            early.copyFrom(ch, 0, other, ch, 0, early.getNumSamples());
        m = AudioAlign::find(early, sr, late, rate);
        check(m.found && std::abs(m.seconds + 2.0) < 0.001, "other starts 2 s late: " + juce::String(m.seconds, 4) + " s");

        juce::AudioBuffer<float> unrelated(2, (int) (20.0 * sr));
        for (int i = 0; i < unrelated.getNumSamples(); ++i)
            unrelated.setSample(0, i, random.nextFloat() * 2.0f - 1.0f);
        m = AudioAlign::find(unrelated, sr, other, rate);
        check(m.correlation < 0.3, "unrelated audio has a low correlation: " + juce::String(m.correlation, 2));
    }

#if JUCE_WINDOWS
    /** Mean brightness 0..255 of a rectangle of an image. */
    double meanLevel(const juce::Image& image, juce::Rectangle<int> area)
    {
        const juce::Image::BitmapData data(image, juce::Image::BitmapData::readOnly);
        double sum = 0.0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
            {
                const auto c = data.getPixelColour(x, y);
                sum += (c.getRed() + c.getGreen() + c.getBlue()) / 3.0;
            }
        return sum / (double) area.getWidth() / (double) area.getHeight();
    }

    /** The frame of `file` closest after `seconds`. */
    juce::Image frameAt(const juce::File& file, double seconds)
    {
        MediaIO::VideoReader reader;
        if (reader.open(file).isNotEmpty())
            return {};
        juce::Image frame;
        double t = 0.0, length = 0.0;
        while (reader.read(frame, t, length))
            if (t + length > seconds)
                return frame;
        return {};
    }

    void testEditRender(const juce::File& folder)
    {
        std::cout << "Take editor: writing, reading and rendering a take" << std::endl;

        // A 3 s take, top half white and bottom half black, with a click at 1.0 s.
        const auto video = folder.getChildFile("Jam_20261212_214500_video.mp4");
        {
            MediaIO::VideoWriter writer;
            auto e = writer.open(video, 320, 240, 30.0);
            juce::Image frame(juce::Image::ARGB, 320, 240, true, juce::SoftwareImageType());
            {
                juce::Graphics g(frame);
                g.fillAll(juce::Colours::black);
                g.setColour(juce::Colours::white);
                g.fillRect(0, 0, 320, 120);
            }
            for (int i = 0; i < 90 && e.isEmpty(); ++i)
                e = writer.write(frame, i / 30.0, 1.0 / 30.0);
            if (e.isEmpty())
                e = writer.finish();
            check(e.isEmpty(), "encoded 90 frames from images: " + (e.isEmpty() ? juce::String("ok") : e));
        }

        MediaIO::VideoReader reader;
        auto e = reader.open(video);
        check(e.isEmpty() && reader.getWidth() == 320 && reader.getHeight() == 240 && std::abs(reader.getDurationSeconds() - 3.0) < 0.1,
              "read back " + juce::String(reader.getWidth()) + "x" + juce::String(reader.getHeight()) + ", "
              + juce::String(reader.getDurationSeconds(), 2) + " s " + e);
        {
            const auto frame = frameAt(video, 1.0);
            const auto top = frame.isValid() ? meanLevel(frame, { 0, 10, 320, 100 }) : -1.0;
            const auto bottom = frame.isValid() ? meanLevel(frame, { 0, 130, 320, 100 }) : -1.0;
            check(top > 220 && bottom < 35, "picture the right way up, colours kept: top " + juce::String(top, 0) + ", bottom " + juce::String(bottom, 0));
        }

        const auto wav = folder.getChildFile("Jam_20261212_214500.wav");
        writeSyntheticWav(wav, 48000.0, 3.5, 1.25);   // the video starts 0.25 s into it: the click is at 1.0 s of video
        folder.getChildFile("Jam_20261212_214500.log").replaceWithText("Offset: video_start_minus_audio_start_ms = 250.0\n");
        const auto take = folder.getChildFile("Jam_20261212_214500.mp4");
        const auto mux = Muxer::mux(video, wav, 0.25, take, Muxer::AudioCodec::alac, nullptr);
        check(mux.ok, "a take to edit: " + (mux.ok ? mux.description : mux.error));

        auto findClick = [](const juce::File& file)
        {
            juce::AudioBuffer<float> audio;
            double sr = 0.0;
            if (MediaIO::readAudio(file, audio, sr).isNotEmpty() || sr <= 0.0)
                return -1.0;
            int peak = 0;
            for (int i = 0; i < audio.getNumSamples(); ++i)
                if (std::abs(audio.getSample(0, i)) > std::abs(audio.getSample(0, peak)))
                    peak = i;
            return peak / sr;
        };

        Edit::Settings s;
        s.title = Edit::titleFromTakeName(take);
        s.titleCentre = { 0.5f, 0.75f };   // on the black half, where it shows
        s.titleHeight = 0.15f;
        s.overlaySeconds = 1.0;
        s.fadeInSeconds = 0.5;
        s.fadeOutSeconds = 0.5;
        s.losslessAudio = true;            // ALAC has no encoder delay: the click time is exact
        const auto out = EditRender::defaultOutput(take);
        check(out.getFileName() == "Jam_20261212_214500_edit.mp4", "output named after the take: " + out.getFileName());

        double lastProgress = 0.0;
        const auto r = EditRender::render(s, take, out, [&](double p) { lastProgress = p; }, nullptr);
        check(r.ok && out.existsAsFile() && lastProgress == 1.0, "rendered: " + (r.ok ? r.description : r.error));
        check(! folder.getChildFile("Jam_20261212_214500_edit_render_video.mp4").exists()
              && ! folder.getChildFile("Jam_20261212_214500_edit_render_audio.wav").exists(), "no temporary files left");

        const auto first = frameAt(out, 0.0);
        check(first.isValid() && meanLevel(first, first.getBounds()) < 25, "fades in from black");
        const auto titled = frameAt(out, 0.9);
        const auto titleArea = juce::Rectangle<int>(100, 160, 120, 40);
        check(titled.isValid() && meanLevel(titled, titleArea) > 10,
              "the title shows on the black half at 0.9 s: " + juce::String(titled.isValid() ? meanLevel(titled, titleArea) : -1.0, 0));
        const auto middle = frameAt(out, 1.6);
        check(middle.isValid() && meanLevel(middle, titleArea) < 5 && meanLevel(middle, { 0, 10, 320, 100 }) > 220,
              "no title and full picture in the middle");

        const auto click = findClick(out);
        check(std::abs(click - 1.0) < 0.002, "the take's sound is lined up with the picture: click at " + juce::String(click, 4) + " s");

        // The sound swapped for "a better render": the same click 3 s into a longer file, found by matching.
        const auto better = folder.getChildFile("better render.wav");
        writeSyntheticWav(better, 44100.0, 10.0, 4.0);
        juce::AudioBuffer<float> takeAudio, otherAudio;
        double takeRate = 0.0, otherRate = 0.0;
        MediaIO::readAudio(take, takeAudio, takeRate);
        MediaIO::readAudio(better, otherAudio, otherRate);
        const auto m = AudioAlign::find(takeAudio, takeRate, otherAudio, otherRate);
        check(m.found && std::abs(m.seconds - 3.0) < 0.002, "found the take in the other file at " + juce::String(m.seconds, 4) + " s");

        s.replacementAudio = better;
        s.replacementOffsetSeconds = m.seconds;
        s.losslessAudio = false;            // AAC at 44.1 kHz
        const auto swapped = EditRender::defaultOutput(take);
        check(swapped.getFileName() == "Jam_20261212_214500_edit_2.mp4", "a second render does not replace the first");
        const auto r2 = EditRender::render(s, take, swapped, nullptr, nullptr);
        check(r2.ok && r2.description.contains("AAC") && r2.description.contains("better render.wav"), "rendered with the other sound: " + (r2.ok ? r2.description : r2.error));
        const auto click2 = findClick(swapped);
        // AAC adds its own delay (Muxer writes it as is): within 50 ms is the measured range of that.
        check(std::abs(click2 - 1.0) < 0.05, "the other sound is lined up: click at " + juce::String(click2, 4) + " s");

        std::cout << "Takes screen: extracting the audio of an MP4" << std::endl;

        auto wavInfo = [](const juce::File& f, double& seconds, int& bits, bool& isFloat)
        {
            juce::WavAudioFormat format;
            std::unique_ptr<juce::AudioFormatReader> r(format.createReaderFor(f.createInputStream().release(), true));
            if (r == nullptr)
                return false;
            seconds = (double) r->lengthInSamples / r->sampleRate;
            bits = (int) r->bitsPerSample;
            isFloat = r->usesFloatingPointData;
            return true;
        };

        // The ALAC take: its WAV is kept, so the audio goes to _audio.wav and the click stays exact.
        const auto extracted = TakeLibrary::audioOutputFor(take);
        check(extracted.getFileName() == "Jam_20261212_214500_audio.wav", "next to the kept WAV: " + extracted.getFileName());
        double lastExtract = 0.0;
        auto x = MediaIO::extractAudio(take, extracted, [&](double p) { lastExtract = p; }, nullptr);
        double seconds = 0.0;
        int bits = 0;
        bool isFloat = false;
        const bool readable = wavInfo(extracted, seconds, bits, isFloat);
        check(x.isEmpty() && readable && bits == 32 && isFloat && seconds > 3.0 && seconds < 3.6 && lastExtract == 1.0,
              "ALAC to a 32-bit float WAV, " + juce::String(seconds, 3) + " s " + x);
        const auto clickX = findClick(extracted);
        check(std::abs(clickX - 1.0) < 0.002, "extracted ALAC keeps the click at " + juce::String(clickX, 4) + " s");

        // The AAC render.
        const auto extractedAac = TakeLibrary::audioOutputFor(swapped);
        x = MediaIO::extractAudio(swapped, extractedAac, nullptr, nullptr);
        const auto clickAac = findClick(extractedAac);
        check(x.isEmpty() && extractedAac.getFileName() == "Jam_20261212_214500_edit_2.wav" && std::abs(clickAac - 1.0) < 0.05,
              "AAC extracted to " + extractedAac.getFileName() + ", click at " + juce::String(clickAac, 4) + " s " + x);

        // Stopped at once: nothing written, no temporary file left.
        const auto before = folder.findChildFiles(juce::File::findFiles, false).size();
        const auto stopped = folder.getChildFile("stopped.wav");
        x = MediaIO::extractAudio(take, stopped, nullptr, [] { return true; });
        check(x == "stopped" && ! stopped.exists() && folder.findChildFiles(juce::File::findFiles, false).size() == before,
              "a stopped extraction leaves nothing: " + x);

        x = MediaIO::extractAudio(video, folder.getChildFile("none.wav"), nullptr, nullptr);
        check(x.contains("no audio") && ! folder.getChildFile("none.wav").exists(), "a video without sound: " + x);
    }
#endif

    /** The Takes screen's file work, on empty stand-in files: list, names, rename. */
    void testTakeLibrary(const juce::File& folder)
    {
        std::cout << "Takes screen: listing and renaming" << std::endl;

        auto make = [&](const juce::String& name, int secondsAgo)
        {
            const auto f = folder.getChildFile(name);
            f.replaceWithText("x");
            f.setLastModificationTime(juce::Time::getCurrentTime() - juce::RelativeTime::seconds(secondsAgo));
            return f;
        };
        const auto take = make("Song_20261220_100000.mp4", 30);
        make("Song_20261220_100000.wav", 30);
        make("Song_20261220_100000.log", 30);
        const auto edit = make("Song_20261220_100000_edit_2.mp4", 10);
        make("Song_20261220_110000_video.mp4", 5);
        const auto other = make("Random Noises.mp4", 20);

        const auto list = TakeLibrary::scan(folder);
        check(list.size() == 3, "3 takes listed, the camera's _video.mp4 left out: " + juce::String(list.size()));
        if (list.size() == 3)
        {
            check(list[0].mp4 == edit && list[1].mp4 == other && list[2].mp4 == take, "newest first");
            check(list[0].isEdit && ! list[1].isEdit && ! list[2].isEdit, "edited takes marked");
            check(list[2].hasWav && ! list[1].hasWav, "kept WAV seen");
        }

        check(TakeLibrary::audioOutputFor(other).getFileName() == "Random Noises.wav", "audio goes to <name>.wav");
        check(TakeLibrary::audioOutputFor(take).getFileName() == "Song_20261220_100000_audio.wav",
              "a kept WAV is not replaced: " + TakeLibrary::audioOutputFor(take).getFileName());
        make("Song_20261220_100000_audio.wav", 1);
        check(TakeLibrary::audioOutputFor(take).getFileName() == "Song_20261220_100000_audio_2.wav", "then _audio_2");

        juce::File renamed;
        auto e = TakeLibrary::rename(take, "Night Drive take 1", renamed);
        check(e.isEmpty() && renamed.getFileName() == "Night Drive take 1.mp4"
              && folder.getChildFile("Night Drive take 1.wav").existsAsFile() && folder.getChildFile("Night Drive take 1.log").existsAsFile()
              && ! take.exists() && ! take.withFileExtension("wav").exists(),
              "rename moves the MP4, its WAV and its .log " + e);

        e = TakeLibrary::rename(other, "Night Drive take 1", renamed);
        check(e.contains("already exists") && other.existsAsFile(), "a taken name is refused, nothing moves: " + e);
        e = TakeLibrary::rename(other, "a/b", renamed);
        check(e.isNotEmpty() && other.existsAsFile(), "a name with a slash is refused: " + e);
        e = TakeLibrary::rename(other, "  ", renamed);
        check(e.isNotEmpty(), "an empty name is refused");
    }

    void testClosedCamera()
    {
        std::cout << "A camera that was never opened fails takes at once" << std::endl;

        VideoCapture video;   // no thread, no camera
        check(! video.isOpen(), "not open after construction");
        auto take = std::make_shared<VideoTake>();
        video.startRecording(take);
       #if JUCE_WINDOWS
        check(take->closed.load() && take->error == "camera closed", "take closed with 'camera closed'");
       #else
        // No capture on this platform yet: the take still closes at once, with an error.
        check(take->closed.load() && take->error.isNotEmpty(), "take closed with: " + take->error);
       #endif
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

        for (auto& t : files(folder, "*.log"))
            std::cout << "  log " << t.getFileName() << ":\n" << t.loadFileAsString() << std::endl;
    }
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juce;

    // DawCamTests --mux <video.mp4> <take.wav> <video_minus_audio_seconds> <out.mp4> [alac]
    // Muxes existing files; touches no camera.
    if ((argc == 6 || argc == 7) && juce::String(argv[1]) == "--mux")
    {
        const auto codec = argc == 7 && juce::String(argv[6]) == "alac" ? Muxer::AudioCodec::alac : Muxer::AudioCodec::aac;
        const auto r = Muxer::mux(juce::File(argv[2]), juce::File(argv[3]), juce::String(argv[4]).getDoubleValue(),
                                  juce::File(argv[5]), codec, nullptr);
        std::cout << (r.ok ? "MUX OK: " + r.description : "MUX FAILED: " + r.error) << std::endl;
        return r.ok ? 0 : 1;
    }

    // DawCamTests --edit <take.mp4> <out.mp4> [image.png]: renders an edit of a real take the way
    // DawCam Editor does, with the title from the file name, 1 s fades and the take's own sound.
    if ((argc == 4 || argc == 5) && juce::String(argv[1]) == "--edit")
    {
        const auto takeFile = juce::File::getCurrentWorkingDirectory().getChildFile(argv[2]);
        const auto outFile = juce::File::getCurrentWorkingDirectory().getChildFile(argv[3]);
        Edit::Settings s;
        s.title = Edit::titleFromTakeName(takeFile);
        if (argc == 5)
            s.image = juce::File::getCurrentWorkingDirectory().getChildFile(argv[4]);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        int lastPercent = -1;
        const auto r = EditRender::render(s, takeFile, outFile, [&](double p)
        {
            const auto percent = (int) (p * 100.0);
            if (percent / 10 != lastPercent / 10)
                std::cout << percent << "% " << std::flush;
            lastPercent = percent;
        }, nullptr);
        std::cout << std::endl << (r.ok ? "EDIT OK: " + r.description : "EDIT FAILED: " + r.error)
                  << " in " << juce::String((juce::Time::getMillisecondCounterHiRes() - started) / 1000.0, 1) << " s, title \""
                  << s.title << "\"" << std::endl;
        return r.ok ? 0 : 1;
    }

    // DawCamTests --list-cameras: which cameras the plugin may open. Opens none.
    if (argc == 2 && juce::String(argv[1]) == "--list-cameras")
    {
        for (auto& line : VideoCapture::describeDevices())
            std::cout << line << std::endl;
        return 0;
    }

    auto root = argc > 1 &&juce::String(argv[1]) != "--no-video"
                  ? juce::File::getCurrentWorkingDirectory().getChildFile(argv[1])
                  : juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("DawCamTests");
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

   #if JUCE_WINDOWS
    // The sample log holds Windows paths, which are not absolute paths elsewhere.
    testLiveSetFolder();
    testTakeNames();
   #endif
    testClosedCamera();
    testAudioTakes(audioFolder);
   #if JUCE_WINDOWS
    const auto muxFolder = root.getChildFile("mux");
    muxFolder.createDirectory();
    testSyntheticMux(muxFolder);
   #endif
    testEditModel();
    testAudioAlign();
    {
        const auto libraryFolder = root.getChildFile("library");
        libraryFolder.createDirectory();
        testTakeLibrary(libraryFolder);
    }
   #if JUCE_WINDOWS
    const auto editFolder = root.getChildFile("edit");
    editFolder.createDirectory();
    testEditRender(editFolder);
   #endif
    if (withVideo)
        testVideo(videoFolder);

    std::cout << (failures == 0 ? "ALL PASSED" : juce::String(failures) + " FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
