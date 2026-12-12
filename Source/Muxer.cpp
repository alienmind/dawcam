#include "Muxer.h"

#include <juce_audio_formats/juce_audio_formats.h>

bool Muxer::isSupportedSampleRate(double rate, AudioCodec codec) noexcept
{
    if (codec == AudioCodec::alac)
        return rate >= 8000.0 && rate <= 384000.0;
    return rate == 44100.0 || rate == 48000.0;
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
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace
{
    juce::String hr2s(HRESULT hr)
    {
        return "0x" + juce::String::toHexString((juce::uint32) hr);
    }

    // COM and Media Foundation for the calling thread, for the length of one mux.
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

    constexpr int framesPerAudioSample = 1024;   // one AAC frame
    constexpr UINT32 aacBytesPerSecond = 24000;  // 192 kbit/s, the encoder's highest setting
}

Muxer::Result Muxer::mux(const juce::File& videoOnly, const juce::File& wav, double videoMinusAudioSeconds,
                         const juce::File& out, AudioCodec codec, const std::function<bool()>& shouldAbort)
{
    Result result;
    auto fail = [&](const juce::String& why)
    {
        result.ok = false;
        result.error = why;
        return result;
    };

    //==========================================================================
    // The WAV
    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatReader> audio(wavFormat.createReaderFor(new juce::FileInputStream(wav), true));
    if (audio == nullptr)
        return fail("cannot read " + wav.getFileName());

    const auto rate = audio->sampleRate;
    const auto channels = (int) audio->numChannels;
    const bool alac = codec == AudioCodec::alac;
    if (! isSupportedSampleRate(rate, codec))
        return fail(alac ? "ALAC cannot take " + juce::String(rate, 0) + " Hz"
                         : "AAC needs 44100 or 48000 Hz, the take is " + juce::String(rate, 0) + " Hz");
    if (channels != 1 && channels != 2)
        return fail("the MP4 audio here supports mono or stereo, the take has " + juce::String(channels) + " channels");

    // AAC is fed 16-bit PCM, ALAC 24-bit: the most each encoder keeps.
    const int pcmBytes = alac ? 3 : 2;

    MediaFoundationScope mfScope;
    if (FAILED(mfScope.mf))
        return fail("Media Foundation did not start (" + hr2s(mfScope.mf) + ")");

    //==========================================================================
    // The video, read without decoding
    ComPtr<IMFSourceReader> reader;
    auto hr = MFCreateSourceReaderFromURL(videoOnly.getFullPathName().toWideCharPointer(), nullptr, &reader);
    if (FAILED(hr))
        return fail("cannot open " + videoOnly.getFileName() + " (" + hr2s(hr) + ")");

    reader->SetStreamSelection((DWORD) MF_SOURCE_READER_ALL_STREAMS, FALSE);
    reader->SetStreamSelection((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);

    ComPtr<IMFMediaType> videoType;
    hr = reader->GetNativeMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &videoType);
    if (SUCCEEDED(hr))
        hr = reader->SetCurrentMediaType((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, videoType.Get());
    if (FAILED(hr))
        return fail("cannot read the H.264 stream (" + hr2s(hr) + ")");

    //==========================================================================
    // The output
    out.deleteFile();

    ComPtr<IMFSinkWriter> writer;
    hr = MFCreateSinkWriterFromURL(out.getFullPathName().toWideCharPointer(), nullptr, nullptr, &writer);
    if (FAILED(hr))
        return fail("cannot create " + out.getFileName() + " (" + hr2s(hr) + ")");

    auto abandon = [&](const juce::String& why)
    {
        writer.Reset();
        reader.Reset();
        out.deleteFile();
        return fail(why);
    };

    DWORD videoStream = 0, audioStream = 0;
    hr = writer->AddStream(videoType.Get(), &videoStream);
    if (SUCCEEDED(hr))
        hr = writer->SetInputMediaType(videoStream, videoType.Get(), nullptr);  // same type: copied, not re-encoded
    if (FAILED(hr))
        return abandon("the MP4 writer refused the H.264 stream (" + hr2s(hr) + ")");

    const juce::String codecName = alac ? "ALAC" : "AAC";
    ComPtr<IMFMediaType> encodedType;
    MFCreateMediaType(&encodedType);
    encodedType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    encodedType->SetGUID(MF_MT_SUBTYPE, alac ? MFAudioFormat_ALAC : MFAudioFormat_AAC);
    encodedType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, (UINT32) pcmBytes * 8);
    encodedType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) rate);
    encodedType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, (UINT32) channels);
    if (! alac)
        encodedType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, aacBytesPerSecond);

    hr = writer->AddStream(encodedType.Get(), &audioStream);
    if (FAILED(hr))
        return abandon("the " + codecName + " encoder or the MP4 writer refused " + juce::String(rate, 0) + " Hz "
                       + juce::String(channels) + " ch (" + hr2s(hr) + ")");

    ComPtr<IMFMediaType> pcmType;
    MFCreateMediaType(&pcmType);
    pcmType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    pcmType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
    pcmType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, (UINT32) pcmBytes * 8);
    pcmType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, (UINT32) rate);
    pcmType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, (UINT32) channels);
    pcmType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, (UINT32) (channels * pcmBytes));
    pcmType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, (UINT32) (rate * channels * pcmBytes));
    pcmType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);

    hr = writer->SetInputMediaType(audioStream, pcmType.Get(), nullptr);
    if (FAILED(hr))
        return abandon("the " + codecName + " encoder refused " + juce::String(pcmBytes * 8) + "-bit PCM (" + hr2s(hr) + ")");

    hr = writer->BeginWriting();
    if (FAILED(hr))
        return abandon("cannot start writing " + out.getFileName() + " (" + hr2s(hr) + ")");

    //==========================================================================
    // Audio frame k of the MP4 is WAV sample k + skip: a positive offset means the video
    // started later, so the audio before it is dropped; a negative one pads with silence.
    const auto skip = (juce::int64) std::llround(videoMinusAudioSeconds * rate);
    const auto wavLength = audio->lengthInSamples;
    const auto outFrames = juce::jmax<juce::int64>(0, wavLength - skip);
    juce::int64 framesDone = 0;
    LONGLONG videoZero = -1;

    juce::AudioBuffer<float> block(channels, framesPerAudioSample);

    // Writes audio until its time reaches `untilTime` (100 ns units, relative to the first
    // video frame), or to the end of the WAV when untilTime is negative.
    auto writeAudioUntil = [&](LONGLONG untilTime) -> HRESULT
    {
        while (framesDone < outFrames)
        {
            const auto time = (LONGLONG) ((double) framesDone * 1.0e7 / rate);
            if (untilTime >= 0 && time >= untilTime)
                break;

            const auto n = (int) juce::jmin<juce::int64>(framesPerAudioSample, outFrames - framesDone);
            block.clear();

            // Source range in the WAV, part of it may be before 0 (silence).
            const auto from = framesDone + skip;
            const auto readStart = juce::jmax<juce::int64>(0, from);
            const auto offsetInBlock = (int) (readStart - from);
            if (offsetInBlock < n)
                audio->read(&block, offsetInBlock, n - offsetInBlock, readStart, true, true);

            ComPtr<IMFMediaBuffer> buffer;
            const auto bytes = (DWORD) (n * channels * pcmBytes);
            auto r = MFCreateMemoryBuffer(bytes, &buffer);
            if (FAILED(r))
                return r;

            BYTE* data = nullptr;
            r = buffer->Lock(&data, nullptr, nullptr);
            if (FAILED(r))
                return r;

            // Little-endian signed PCM, clipped to full scale.
            const auto fullScale = pcmBytes == 3 ? 8388607.0 : 32767.0;
            auto* pcm = data;
            for (int i = 0; i < n; ++i)
            {
                for (int ch = 0; ch < channels; ++ch)
                {
                    const auto v = (juce::int32) std::lround(juce::jlimit(-1.0, 1.0, (double) block.getSample(ch, i)) * fullScale);
                    for (int b = 0; b < pcmBytes; ++b)
                        *pcm++ = (BYTE) ((juce::uint32) v >> (8 * b));
                }
            }

            buffer->Unlock();
            buffer->SetCurrentLength(bytes);

            ComPtr<IMFSample> sample;
            MFCreateSample(&sample);
            sample->AddBuffer(buffer.Get());
            sample->SetSampleTime(juce::jmax<LONGLONG>(0, videoZero) + time);
            sample->SetSampleDuration((LONGLONG) ((double) n * 1.0e7 / rate));

            r = writer->WriteSample(audioStream, sample.Get());
            if (FAILED(r))
                return r;

            framesDone += n;
        }
        return S_OK;
    };

    //==========================================================================
    // Interleave: before each video frame, the audio up to its time.
    juce::int64 videoFrames = 0;
    for (;;)
    {
        if (shouldAbort != nullptr && shouldAbort())
            return abandon("stopped before it finished");

        DWORD actual = 0, flags = 0;
        LONGLONG timestamp = 0;
        ComPtr<IMFSample> sample;
        hr = reader->ReadSample((DWORD) MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &actual, &flags, &timestamp, &sample);
        if (FAILED(hr))
            return abandon("reading the video failed (" + hr2s(hr) + ")");

        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            break;

        if (sample == nullptr)
            continue;

        if (videoZero < 0)
            videoZero = timestamp;

        hr = writeAudioUntil(timestamp - videoZero);
        if (FAILED(hr))
            return abandon("encoding the audio failed (" + hr2s(hr) + ")");

        hr = writer->WriteSample(videoStream, sample.Get());
        if (FAILED(hr))
            return abandon("writing the video failed (" + hr2s(hr) + ")");

        ++videoFrames;
    }

    if (videoFrames == 0)
        return abandon(videoOnly.getFileName() + " has no frames");

    hr = writeAudioUntil(-1);
    if (FAILED(hr))
        return abandon("encoding the audio failed (" + hr2s(hr) + ")");

    hr = writer->Finalize();
    if (FAILED(hr))
        return abandon("cannot finalize " + out.getFileName() + " (" + hr2s(hr) + ")");

    writer.Reset();
    reader.Reset();

    result.ok = true;
    result.description = (alac ? juce::String("ALAC lossless 24-bit")
                               : "AAC " + juce::String(aacBytesPerSecond * 8 / 1000) + " kbit/s")
                       + ", " + juce::String(rate, 0) + " Hz, " + juce::String(channels) + " ch";
    return result;
}

#else

Muxer::Result Muxer::mux(const juce::File&, const juce::File&, double, const juce::File&, AudioCodec, const std::function<bool()>&)
{
    Result r;
    r.error = "muxing is only implemented on Windows";
    return r;
}

#endif
