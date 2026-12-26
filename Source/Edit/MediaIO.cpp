#include "MediaIO.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace MediaIO
{
    namespace
    {
        /** Silence before `startSeconds` < 0, then `source` samples, into `out`. */
        void placeAudio(juce::AudioBuffer<float>& out, const juce::AudioBuffer<float>& source, int padFrames)
        {
            juce::AudioBuffer<float> placed(source.getNumChannels(), padFrames + source.getNumSamples());
            placed.clear();
            for (int ch = 0; ch < source.getNumChannels(); ++ch)
                placed.copyFrom(ch, padFrames, source, ch, 0, source.getNumSamples());
            out = std::move(placed);
        }

        /** WAV, AIFF, FLAC and Ogg through JUCE: exact, and seekable without decoding the start. */
        bool readWithJuce(const juce::File& file, juce::AudioBuffer<float>& out, double& rate,
                          double startSeconds, double maxSeconds)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
            if (reader == nullptr)
                return false;

            rate = reader->sampleRate;
            const auto pad = startSeconds < 0.0 ? (int) std::llround(-startSeconds * rate) : 0;
            const auto from = startSeconds > 0.0 ? (juce::int64) std::llround(startSeconds * rate) : 0;
            const auto wanted = (juce::int64) std::llround(maxSeconds * rate) - pad;
            const auto length = (int) juce::jlimit<juce::int64>(0, std::numeric_limits<int>::max() / 2,
                                                                juce::jmin(wanted, reader->lengthInSamples - from));
            juce::AudioBuffer<float> data((int) reader->numChannels, juce::jmax(0, length));
            if (length > 0)
                reader->read(&data, 0, length, from, true, true);
            placeAudio(out, data, pad);
            return true;
        }
    }
}

#if JUCE_WINDOWS

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace MediaIO
{
    namespace
    {
        juce::String hr2s(HRESULT hr)
        {
            return "0x" + juce::String::toHexString((juce::uint32) hr);
        }

        // COM and Media Foundation for the thread that owns the object. A thread that is already
        // single-threaded COM (a message thread) gets RPC_E_CHANGED_MODE: Media Foundation works there too.
        struct MediaFoundationScope
        {
            MediaFoundationScope()
            {
                com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                mf = MFStartup(MF_VERSION);
            }

            ~MediaFoundationScope()
            {
                if (SUCCEEDED(mf))  MFShutdown();
                if (SUCCEEDED(com)) CoUninitialize();
            }

            HRESULT com, mf;
        };

        constexpr double ticksPerSecond = 1.0e7;   // Media Foundation times are in 100 ns
    }

    //==============================================================================
    struct VideoReader::Impl
    {
        MediaFoundationScope mfScope;
        ComPtr<IMFSourceReader> reader;
        int bufferWidth = 0, bufferHeight = 0, width = 0, height = 0, cropX = 0, cropY = 0;
        LONG stride = 0;
        double duration = 0.0, fps = 30.0;
        LONGLONG zero = 0;
        juce::String error;

        juce::String readFormat()
        {
            ComPtr<IMFMediaType> type;
            auto hr = reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, &type);
            if (FAILED(hr))
                return "no video format (" + hr2s(hr) + ")";

            UINT32 w = 0, h = 0;
            MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &w, &h);
            bufferWidth = (int) w;
            bufferHeight = (int) h;
            stride = (LONG) (INT32) MFGetAttributeUINT32(type.Get(), MF_MT_DEFAULT_STRIDE, w * 4);

            // H.264 codes 1080 lines as 1088: the aperture says which part is the picture.
            MFVideoArea area {};
            UINT32 size = 0;
            if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*) &area, sizeof(area), &size)) && size == sizeof(area))
            {
                cropX = area.OffsetX.value;
                cropY = area.OffsetY.value;
                width = (int) area.Area.cx;
                height = (int) area.Area.cy;
            }
            else
            {
                cropX = cropY = 0;
                width = bufferWidth;
                height = bufferHeight;
            }

            UINT32 num = 0, den = 0;
            if (SUCCEEDED(MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &num, &den)) && num > 0 && den > 0)
                fps = (double) num / (double) den;
            return {};
        }

        bool seekTicks(LONGLONG ticks)
        {
            PROPVARIANT position;
            InitPropVariantFromInt64(juce::jmax<LONGLONG>(0, ticks), &position);
            const auto hr = reader->SetCurrentPosition(GUID_NULL, position);
            PropVariantClear(&position);
            return SUCCEEDED(hr);
        }

        bool copyFrame(IMFSample* sample, juce::Image& frame)
        {
            ComPtr<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(&buffer)))
                return false;

            BYTE* scan0 = nullptr;
            LONG pitch = 0;
            ComPtr<IMF2DBuffer> buffer2d;
            BYTE* locked = nullptr;
            const bool is2d = SUCCEEDED(buffer.As(&buffer2d)) && SUCCEEDED(buffer2d->Lock2D(&scan0, &pitch));
            if (! is2d)
            {
                DWORD length = 0;
                if (FAILED(buffer->Lock(&locked, nullptr, &length)))
                    return false;
                pitch = stride;
                // A negative stride is a bottom-up image: the first row is the last in memory.
                scan0 = pitch < 0 ? locked + (size_t) (bufferHeight - 1) * (size_t) (-pitch) : locked;
            }

            if (! frame.isValid() || frame.getWidth() != width || frame.getHeight() != height)
                // Software pixels: JUCE 8's native images on Windows may live on the GPU (Direct2D).
                frame = juce::Image(juce::Image::ARGB, width, height, false, juce::SoftwareImageType());

            {
                juce::Image::BitmapData out(frame, juce::Image::BitmapData::writeOnly);
                for (int y = 0; y < height; ++y)
                {
                    const auto* src = scan0 + (ptrdiff_t) (y + cropY) * pitch + (ptrdiff_t) cropX * 4;
                    auto* dst = out.getLinePointer(y);
                    std::memcpy(dst, src, (size_t) width * 4);
                    // RGB32's fourth byte is padding, often 0: make the pixels opaque.
                    for (int x = 0; x < width; ++x)
                        dst[x * 4 + 3] = 255;
                }
            }

            if (is2d)
                buffer2d->Unlock2D();
            else
                buffer->Unlock();
            return true;
        }
    };

    VideoReader::VideoReader() : impl(std::make_unique<Impl>()) {}
    VideoReader::~VideoReader() = default;

    juce::String VideoReader::open(const juce::File& file)
    {
        auto& d = *impl;
        if (FAILED(d.mfScope.mf))
            return "Media Foundation did not start (" + hr2s(d.mfScope.mf) + ")";

        ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(&attrs, 1);
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);   // YUV to RGB32 in the reader

        auto hr = MFCreateSourceReaderFromURL(file.getFullPathName().toWideCharPointer(), attrs.Get(), &d.reader);
        if (FAILED(hr))
            return "cannot open " + file.getFileName() + " (" + hr2s(hr) + ")";

        d.reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        hr = d.reader->SetStreamSelection((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
        if (FAILED(hr))
            return file.getFileName() + " has no video";

        ComPtr<IMFMediaType> rgb;
        MFCreateMediaType(&rgb);
        rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        hr = d.reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, rgb.Get());
        if (FAILED(hr))
            return "cannot decode the video of " + file.getFileName() + " (" + hr2s(hr) + ")";

        if (auto e = d.readFormat(); e.isNotEmpty())
            return e;

        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(d.reader->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &value)))
            d.duration = (double) value.uhVal.QuadPart / ticksPerSecond;
        PropVariantClear(&value);

        // Frame times are given from the first frame; a camera's file may not start at 0.
        DWORD actual = 0, flags = 0;
        LONGLONG first = 0;
        ComPtr<IMFSample> sample;
        for (int tries = 0; tries < 100 && sample == nullptr; ++tries)
        {
            hr = d.reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &actual, &flags, &first, &sample);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                return file.getFileName() + " has no frames";
        }
        d.zero = first;
        d.duration = juce::jmax(0.0, d.duration - (double) first / ticksPerSecond);
        d.seekTicks(0);
        return {};
    }

    int VideoReader::getWidth() const noexcept { return impl->width; }
    int VideoReader::getHeight() const noexcept { return impl->height; }
    double VideoReader::getDurationSeconds() const noexcept { return impl->duration; }
    double VideoReader::getFrameRate() const noexcept { return impl->fps; }
    juce::String VideoReader::getError() const { return impl->error; }

    bool VideoReader::seek(double seconds)
    {
        return impl->reader != nullptr && impl->seekTicks(impl->zero + (LONGLONG) std::llround(seconds * ticksPerSecond));
    }

    bool VideoReader::read(juce::Image& frame, double& seconds, double& durationSeconds)
    {
        auto& d = *impl;
        if (d.reader == nullptr)
            return false;

        for (;;)
        {
            DWORD actual = 0, flags = 0;
            LONGLONG time = 0;
            ComPtr<IMFSample> sample;
            const auto hr = d.reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &actual, &flags, &time, &sample);
            if (FAILED(hr))
            {
                d.error = "reading the video failed (" + hr2s(hr) + ")";
                return false;
            }
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                return false;
            if ((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) != 0)
                if (auto e = d.readFormat(); e.isNotEmpty())
                {
                    d.error = e;
                    return false;
                }
            if (sample == nullptr)
                continue;

            LONGLONG length = 0;
            if (FAILED(sample->GetSampleDuration(&length)) || length <= 0)
                length = (LONGLONG) (ticksPerSecond / d.fps);

            if (! d.copyFrame(sample.Get(), frame))
            {
                d.error = "cannot read a decoded frame";
                return false;
            }
            seconds = (double) (time - d.zero) / ticksPerSecond;
            durationSeconds = (double) length / ticksPerSecond;
            return true;
        }
    }

    //==============================================================================
    struct VideoWriter::Impl
    {
        MediaFoundationScope mfScope;
        ComPtr<IMFSinkWriter> writer;
        DWORD stream = 0;
        int width = 0, height = 0;
        std::vector<BYTE> nv12;
    };

    VideoWriter::VideoWriter() : impl(std::make_unique<Impl>()) {}
    VideoWriter::~VideoWriter() = default;

    juce::String VideoWriter::open(const juce::File& file, int width, int height, double frameRate)
    {
        auto& d = *impl;
        if (FAILED(d.mfScope.mf))
            return "Media Foundation did not start (" + hr2s(d.mfScope.mf) + ")";

        // NV12 needs even sizes; a missing last row or column of an odd size is not seen.
        d.width = width & ~1;
        d.height = height & ~1;
        if (d.width < 16 || d.height < 16)
            return "the picture is too small";

        file.deleteFile();
        ComPtr<IMFAttributes> attrs;
        MFCreateAttributes(&attrs, 1);
        attrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);

        auto hr = MFCreateSinkWriterFromURL(file.getFullPathName().toWideCharPointer(), nullptr, attrs.Get(), &d.writer);
        if (FAILED(hr))
            return "cannot create " + file.getFileName() + " (" + hr2s(hr) + ")";

        // About 0.12 bit per pixel and frame: 8 Mbit/s at 1080p30, 30 at 2160p30.
        const auto fps = frameRate > 1.0 ? frameRate : 30.0;
        const auto bitrate = juce::jlimit(4.0e6, 100.0e6, (double) d.width * d.height * fps * 0.12);
        const auto fpsNum = (UINT32) std::llround(fps * 1000.0);

        ComPtr<IMFMediaType> outType, inType;
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        outType->SetUINT32(MF_MT_AVG_BITRATE, (UINT32) bitrate);
        outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        MFSetAttributeSize(outType.Get(), MF_MT_FRAME_SIZE, (UINT32) d.width, (UINT32) d.height);
        MFSetAttributeRatio(outType.Get(), MF_MT_FRAME_RATE, fpsNum, 1000);
        MFSetAttributeRatio(outType.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        outType->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        outType->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);

        MFCreateMediaType(&inType);
        outType->CopyAllItems(inType.Get());
        inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        inType->DeleteItem(MF_MT_AVG_BITRATE);

        hr = d.writer->AddStream(outType.Get(), &d.stream);
        if (SUCCEEDED(hr)) hr = d.writer->SetInputMediaType(d.stream, inType.Get(), nullptr);
        if (SUCCEEDED(hr)) hr = d.writer->BeginWriting();
        if (FAILED(hr))
        {
            d.writer.Reset();
            file.deleteFile();
            return "the H.264 encoder refused " + juce::String(d.width) + "x" + juce::String(d.height) + " (" + hr2s(hr) + ")";
        }

        d.nv12.resize((size_t) d.width * (size_t) d.height * 3 / 2);
        return {};
    }

    juce::String VideoWriter::write(const juce::Image& frame, double seconds, double durationSeconds)
    {
        auto& d = *impl;
        if (d.writer == nullptr)
            return "not open";
        if (frame.getWidth() < d.width || frame.getHeight() < d.height)
            return "the frame is smaller than the video";

        // RGB to NV12, BT.709 limited range, in 8-bit fixed point; chroma is the mean of each 2x2 block.
        {
            const juce::Image::BitmapData in(frame, juce::Image::BitmapData::readOnly);
            auto* yPlane = d.nv12.data();
            auto* uvPlane = d.nv12.data() + (size_t) d.width * (size_t) d.height;
            for (int y = 0; y < d.height; y += 2)
            {
                const auto* row0 = in.getLinePointer(y);
                const auto* row1 = in.getLinePointer(y + 1);
                auto* y0 = yPlane + (size_t) y * (size_t) d.width;
                auto* y1 = y0 + d.width;
                auto* uv = uvPlane + (size_t) (y / 2) * (size_t) d.width;
                for (int x = 0; x < d.width; x += 2)
                {
                    int rs = 0, gs = 0, bs = 0;
                    auto luma = [&](const juce::uint8* p, BYTE* out)
                    {
                        // JUCE's ARGB pixels are B, G, R, A in memory on little-endian machines.
                        const int b = p[0], g = p[1], r = p[2];
                        rs += r; gs += g; bs += b;
                        *out = (BYTE) (((47 * r + 157 * g + 16 * b + 128) >> 8) + 16);
                    };
                    luma(row0 + x * in.pixelStride, y0 + x);
                    luma(row0 + (x + 1) * in.pixelStride, y0 + x + 1);
                    luma(row1 + x * in.pixelStride, y1 + x);
                    luma(row1 + (x + 1) * in.pixelStride, y1 + x + 1);
                    // Sums of 4 pixels: divide by 4 inside the shift (8 + 2 bits).
                    uv[x]     = (BYTE) ((-26 * rs - 87 * gs + 112 * bs + (128 << 10) + 512) >> 10);
                    uv[x + 1] = (BYTE) ((112 * rs - 102 * gs - 10 * bs + (128 << 10) + 512) >> 10);
                }
            }
        }

        ComPtr<IMFMediaBuffer> buffer;
        const auto bytes = (DWORD) d.nv12.size();
        auto hr = MFCreateMemoryBuffer(bytes, &buffer);
        BYTE* data = nullptr;
        if (SUCCEEDED(hr)) hr = buffer->Lock(&data, nullptr, nullptr);
        if (FAILED(hr))
            return "out of memory for a frame (" + hr2s(hr) + ")";
        std::memcpy(data, d.nv12.data(), bytes);
        buffer->Unlock();
        buffer->SetCurrentLength(bytes);

        ComPtr<IMFSample> sample;
        MFCreateSample(&sample);
        sample->AddBuffer(buffer.Get());
        sample->SetSampleTime((LONGLONG) std::llround(seconds * ticksPerSecond));
        sample->SetSampleDuration((LONGLONG) std::llround(durationSeconds * ticksPerSecond));
        hr = d.writer->WriteSample(d.stream, sample.Get());
        return SUCCEEDED(hr) ? juce::String() : "encoding a frame failed (" + hr2s(hr) + ")";
    }

    juce::String VideoWriter::finish()
    {
        auto& d = *impl;
        if (d.writer == nullptr)
            return "not open";
        const auto hr = d.writer->Finalize();
        d.writer.Reset();
        return SUCCEEDED(hr) ? juce::String() : "cannot finalize the video (" + hr2s(hr) + ")";
    }

    //==============================================================================
    juce::String readAudio(const juce::File& file, juce::AudioBuffer<float>& out, double& sampleRate,
                           double startSeconds, double maxSeconds)
    {
        if (! file.existsAsFile())
            return file.getFullPathName() + " does not exist";
        if (readWithJuce(file, out, sampleRate, startSeconds, maxSeconds))
            return {};

        // MP3, AAC, M4A, the audio of an MP4: Media Foundation's decoders, as 32-bit float.
        MediaFoundationScope mfScope;
        if (FAILED(mfScope.mf))
            return "Media Foundation did not start (" + hr2s(mfScope.mf) + ")";

        ComPtr<IMFSourceReader> reader;
        auto hr = MFCreateSourceReaderFromURL(file.getFullPathName().toWideCharPointer(), nullptr, &reader);
        if (FAILED(hr))
            return "cannot open " + file.getFileName() + " (" + hr2s(hr) + ")";

        reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        if (FAILED(reader->SetStreamSelection((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE)))
            return file.getFileName() + " has no audio";

        ComPtr<IMFMediaType> floatType;
        MFCreateMediaType(&floatType);
        floatType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        floatType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        hr = reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, floatType.Get());
        ComPtr<IMFMediaType> type;
        if (SUCCEEDED(hr))
            hr = reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, &type);
        if (FAILED(hr))
            return "cannot decode the audio of " + file.getFileName() + " (" + hr2s(hr) + ")";

        const auto channels = (int) MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0);
        sampleRate = (double) MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
        if (channels <= 0 || sampleRate <= 0.0)
            return "unknown audio format in " + file.getFileName();

        const auto skip = startSeconds > 0.0 ? (juce::int64) std::llround(startSeconds * sampleRate) : 0;
        const auto pad = startSeconds < 0.0 ? (int) std::llround(-startSeconds * sampleRate) : 0;
        const auto wanted = (juce::int64) std::llround(maxSeconds * sampleRate) - pad;

        // Decoded from the start and counted: a seek in compressed audio is not sample exact.
        std::vector<float> interleaved;
        juce::int64 position = 0;
        for (;;)
        {
            DWORD actual = 0, flags = 0;
            LONGLONG time = 0;
            ComPtr<IMFSample> sample;
            hr = reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &actual, &flags, &time, &sample);
            if (FAILED(hr))
                return "reading the audio of " + file.getFileName() + " failed (" + hr2s(hr) + ")";
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                break;
            if (sample == nullptr)
                continue;

            ComPtr<IMFMediaBuffer> buffer;
            sample->ConvertToContiguousBuffer(&buffer);
            BYTE* data = nullptr;
            DWORD length = 0;
            if (FAILED(buffer->Lock(&data, nullptr, &length)))
                continue;
            const auto* floats = reinterpret_cast<const float*>(data);
            const auto frames = (juce::int64) (length / sizeof(float) / (DWORD) channels);
            for (juce::int64 f = 0; f < frames; ++f, ++position)
            {
                if (position < skip)
                    continue;
                if (position - skip >= wanted)
                    break;
                interleaved.insert(interleaved.end(), floats + f * channels, floats + (f + 1) * channels);
            }
            buffer->Unlock();
            if (position - skip >= wanted)
                break;
        }

        const auto frames = (int) (interleaved.size() / (size_t) channels);
        juce::AudioBuffer<float> data(channels, frames);
        for (int ch = 0; ch < channels; ++ch)
        {
            auto* dst = data.getWritePointer(ch);
            for (int i = 0; i < frames; ++i)
                dst[i] = interleaved[(size_t) i * (size_t) channels + (size_t) ch];
        }
        placeAudio(out, data, pad);
        return {};
    }

    juce::String extractAudio(const juce::File& in, const juce::File& out,
                              const std::function<void(double)>& progress, const std::function<bool()>& shouldAbort)
    {
        if (! in.existsAsFile())
            return in.getFullPathName() + " does not exist";

        MediaFoundationScope mfScope;
        if (FAILED(mfScope.mf))
            return "Media Foundation did not start (" + hr2s(mfScope.mf) + ")";

        ComPtr<IMFSourceReader> reader;
        auto hr = MFCreateSourceReaderFromURL(in.getFullPathName().toWideCharPointer(), nullptr, &reader);
        if (FAILED(hr))
            return "cannot open " + in.getFileName() + " (" + hr2s(hr) + ")";

        reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
        if (FAILED(reader->SetStreamSelection((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE)))
            return in.getFileName() + " has no audio";

        ComPtr<IMFMediaType> floatType;
        MFCreateMediaType(&floatType);
        floatType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        floatType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        hr = reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, floatType.Get());
        ComPtr<IMFMediaType> type;
        if (SUCCEEDED(hr))
            hr = reader->GetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, &type);
        if (FAILED(hr))
            return "cannot decode the audio of " + in.getFileName() + " (" + hr2s(hr) + ")";

        const auto channels = (int) MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_NUM_CHANNELS, 0);
        const auto rate = (double) MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
        if (channels <= 0 || rate <= 0.0)
            return "unknown audio format in " + in.getFileName();

        double duration = 0.0;
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(reader->GetPresentationAttribute((DWORD) MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &value)))
            duration = (double) value.uhVal.QuadPart / ticksPerSecond;
        PropVariantClear(&value);

        // Written next to the target and moved over it at the end.
        juce::TemporaryFile temp(out);
        std::unique_ptr<juce::AudioFormatWriter> writer;
        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(temp.getFile());
            if (! static_cast<juce::FileOutputStream*>(stream.get())->openedOk())
                return "cannot write " + temp.getFile().getFullPathName();
            juce::WavAudioFormat wav;
            // 32 bits in a WAV writer means IEEE float: the decoder's samples as they are, overs kept.
            writer.reset(wav.createWriterFor(stream.get(), rate, (unsigned int) channels, 32, {}, 0));
            if (writer == nullptr)
                return "the WAV writer refused " + juce::String(rate, 0) + " Hz, " + juce::String(channels) + " ch";
            stream.release();   // the writer owns it now
        }

        juce::HeapBlock<const float*> pointers((size_t) channels);
        juce::AudioBuffer<float> block;
        juce::int64 written = 0;
        for (;;)
        {
            if (shouldAbort != nullptr && shouldAbort())
            {
                writer.reset();
                temp.deleteTemporaryFile();
                return "stopped";
            }

            DWORD actual = 0, flags = 0;
            LONGLONG time = 0;
            ComPtr<IMFSample> sample;
            hr = reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, &actual, &flags, &time, &sample);
            if (FAILED(hr))
            {
                writer.reset();
                temp.deleteTemporaryFile();
                return "reading the audio of " + in.getFileName() + " failed (" + hr2s(hr) + ")";
            }
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
                break;
            if (sample == nullptr)
                continue;

            ComPtr<IMFMediaBuffer> buffer;
            sample->ConvertToContiguousBuffer(&buffer);
            BYTE* data = nullptr;
            DWORD length = 0;
            if (FAILED(buffer->Lock(&data, nullptr, &length)))
                continue;
            const auto* floats = reinterpret_cast<const float*>(data);
            const auto frames = (int) (length / sizeof(float) / (DWORD) channels);
            block.setSize(channels, frames, false, false, true);
            for (int ch = 0; ch < channels; ++ch)
            {
                auto* dst = block.getWritePointer(ch);
                for (int i = 0; i < frames; ++i)
                    dst[i] = floats[(size_t) i * (size_t) channels + (size_t) ch];
                pointers[ch] = block.getReadPointer(ch);
            }
            buffer->Unlock();

            if (! writer->writeFromFloatArrays(pointers.get(), channels, frames))
            {
                writer.reset();
                temp.deleteTemporaryFile();
                return "writing " + out.getFileName() + " failed (is the disk full?)";
            }
            written += frames;
            if (progress != nullptr && duration > 0.0)
                progress(juce::jlimit(0.0, 0.99, (double) written / rate / duration));
        }

        writer.reset();   // writes the WAV header's lengths
        if (written == 0)
        {
            temp.deleteTemporaryFile();
            return in.getFileName() + " has an empty audio track";
        }
        if (! temp.overwriteTargetFileWithTemporary())
            return "cannot replace " + out.getFullPathName();
        if (progress != nullptr)
            progress(1.0);
        return {};
    }
}

#else

namespace MediaIO
{
    struct VideoReader::Impl {};
    VideoReader::VideoReader() : impl(std::make_unique<Impl>()) {}
    VideoReader::~VideoReader() = default;
    juce::String VideoReader::open(const juce::File&) { return "the take editor is only implemented on Windows"; }
    int VideoReader::getWidth() const noexcept { return 0; }
    int VideoReader::getHeight() const noexcept { return 0; }
    double VideoReader::getDurationSeconds() const noexcept { return 0.0; }
    double VideoReader::getFrameRate() const noexcept { return 0.0; }
    bool VideoReader::seek(double) { return false; }
    bool VideoReader::read(juce::Image&, double&, double&) { return false; }
    juce::String VideoReader::getError() const { return {}; }

    struct VideoWriter::Impl {};
    VideoWriter::VideoWriter() : impl(std::make_unique<Impl>()) {}
    VideoWriter::~VideoWriter() = default;
    juce::String VideoWriter::open(const juce::File&, int, int, double) { return "the take editor is only implemented on Windows"; }
    juce::String VideoWriter::write(const juce::Image&, double, double) { return "not open"; }
    juce::String VideoWriter::finish() { return "not open"; }

    juce::String readAudio(const juce::File& file, juce::AudioBuffer<float>& out, double& sampleRate,
                           double startSeconds, double maxSeconds)
    {
        if (readWithJuce(file, out, sampleRate, startSeconds, maxSeconds))
            return {};
        return "cannot read " + file.getFileName();
    }

    juce::String extractAudio(const juce::File&, const juce::File&, const std::function<void(double)>&, const std::function<bool()>&)
    {
        return "audio extraction is only implemented on Windows";
    }
}

#endif
