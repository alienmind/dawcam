#include "EditRender.h"

#include "MediaIO.h"
#include "../Muxer.h"

#include <juce_audio_formats/juce_audio_formats.h>

namespace EditRender
{
    bool offsetFromLog(const juce::String& logText, double& seconds)
    {
        const juce::String key = "video_start_minus_audio_start_ms = ";
        const auto at = logText.indexOf(key);
        if (at < 0)
            return false;
        const auto value = logText.substring(at + key.length()).upToFirstOccurrenceOf("\n", false, false).trim();
        if (value.isEmpty() || ! value.containsOnly("-+.0123456789"))
            return false;
        seconds = value.getDoubleValue() / 1000.0;
        return true;
    }

    TakeAudio findTakeAudio(const juce::File& take)
    {
        TakeAudio a;
        const auto wav = take.withFileExtension("wav");
        double offset = 0.0;
        if (wav.existsAsFile() && offsetFromLog(take.withFileExtension("log").loadFileAsString(), offset))
        {
            // The MP4's audio was cut from the WAV at this offset (Muxer::mux): the same cut here.
            a.file = wav;
            a.startSeconds = offset;
            a.lossless = true;
            return a;
        }
        a.file = take;   // its AAC or ALAC track already starts at the first video frame
        return a;
    }

    juce::File defaultOutput(const juce::File& take)
    {
        const auto base = take.getFileNameWithoutExtension();
        auto out = take.getSiblingFile(base + "_edit.mp4");
        for (int n = 2; out.exists(); ++n)
            out = take.getSiblingFile(base + "_edit_" + juce::String(n) + ".mp4");
        return out;
    }

    Result render(const Edit::Settings& s, const juce::File& take, const juce::File& out,
                  const std::function<void(double)>& progress, const std::function<bool()>& shouldAbort)
    {
        Result result;
        const auto videoFile = out.getSiblingFile(out.getFileNameWithoutExtension() + "_render_video.mp4");
        const auto audioFile = out.getSiblingFile(out.getFileNameWithoutExtension() + "_render_audio.wav");
        auto fail = [&](const juce::String& why)
        {
            videoFile.deleteFile();
            audioFile.deleteFile();
            out.deleteFile();
            result.ok = false;
            result.error = why;
            return result;
        };
        auto aborted = [&] { return shouldAbort != nullptr && shouldAbort(); };
        auto report = [&](double p) { if (progress != nullptr) progress(juce::jlimit(0.0, 1.0, p)); };

        //======================================================================
        // The picture
        MediaIO::VideoReader reader;
        if (auto e = reader.open(take); e.isNotEmpty())
            return fail(e);
        const auto duration = reader.getDurationSeconds();
        if (duration <= 0.0)
            return fail(take.getFileName() + " has no length");

        juce::Image overlay;
        if (s.image.existsAsFile())
        {
            overlay = juce::ImageFileFormat::loadFrom(s.image);
            if (! overlay.isValid())
                return fail("cannot read the picture " + s.image.getFileName());
            overlay = juce::SoftwareImageType().convert(overlay);
        }

        {
            MediaIO::VideoWriter writer;
            if (auto e = writer.open(videoFile, reader.getWidth(), reader.getHeight(), reader.getFrameRate()); e.isNotEmpty())
                return fail(e);

            juce::Image frame;
            double t = 0.0, length = 0.0;
            while (reader.read(frame, t, length))
            {
                if (aborted())
                    return fail("stopped before it finished");

                {
                    juce::Graphics g(frame);
                    const auto area = frame.getBounds().toFloat();
                    // The time in the middle of the frame, so a 1 s fade is symmetric at both ends.
                    const auto mid = t + length * 0.5;
                    Edit::drawOverlays(g, area, s, overlay, Edit::overlayOpacity(s, mid, duration));
                    const auto level = Edit::fadeLevel(s, mid, duration);
                    if (level < 1.0f)
                    {
                        g.setColour(juce::Colours::black.withAlpha(1.0f - level));
                        g.fillRect(area);
                    }
                }

                if (auto e = writer.write(frame, t, length); e.isNotEmpty())
                    return fail(e);
                report(0.9 * t / duration);
            }
            if (reader.getError().isNotEmpty())
                return fail(reader.getError());
            if (auto e = writer.finish(); e.isNotEmpty())
                return fail(e);
        }

        //======================================================================
        // The sound: exactly the length of the picture, from the first video frame, faded.
        juce::File source;
        double start = 0.0;
        if (s.replacementAudio != juce::File())
        {
            source = s.replacementAudio;
            start = s.replacementOffsetSeconds;
        }
        else
        {
            const auto a = findTakeAudio(take);
            source = a.file;
            start = a.startSeconds;
        }

        juce::AudioBuffer<float> audio;
        double rate = 0.0;
        if (auto e = MediaIO::readAudio(source, audio, rate, start, duration + 1.0); e.isNotEmpty())
            return fail(e);
        if (rate <= 0.0 || audio.getNumChannels() == 0)
            return fail(source.getFileName() + " has no audio");

        // Muxer takes mono or stereo: fold anything wider to stereo.
        if (audio.getNumChannels() > 2)
        {
            juce::AudioBuffer<float> stereo(2, audio.getNumSamples());
            stereo.clear();
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                stereo.addFrom(ch % 2, 0, audio, ch, 0, audio.getNumSamples(), 2.0f / (float) audio.getNumChannels());
            audio = std::move(stereo);
        }

        const auto frames = (int) std::llround(duration * rate);
        juce::AudioBuffer<float> shaped(audio.getNumChannels(), frames);
        shaped.clear();
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const auto* src = audio.getReadPointer(ch);
            auto* dst = shaped.getWritePointer(ch);
            const auto available = juce::jmin(frames, audio.getNumSamples());
            for (int i = 0; i < available; ++i)
                dst[i] = src[i] * Edit::fadeLevel(s, ((double) i + 0.5) / rate, duration);
        }

        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w(wav.createWriterFor(new juce::FileOutputStream(audioFile), rate,
                                                                            (unsigned int) shaped.getNumChannels(), 32, {}, 0));
            if (w == nullptr || ! w->writeFromAudioSampleBuffer(shaped, 0, shaped.getNumSamples()))
                return fail("cannot write the sound to " + audioFile.getFileName());
        }

        //======================================================================
        // Together: no offset, the sound was cut to the first frame above.
        auto codec = s.losslessAudio ? Muxer::AudioCodec::alac : Muxer::AudioCodec::aac;
        juce::String note;
        if (codec == Muxer::AudioCodec::aac && ! Muxer::isSupportedSampleRate(rate, codec))
        {
            codec = Muxer::AudioCodec::alac;
            note = " (AAC cannot take " + juce::String(rate, 0) + " Hz)";
        }
        report(0.92);
        const auto mux = Muxer::mux(videoFile, audioFile, 0.0, out, codec, shouldAbort);
        videoFile.deleteFile();
        audioFile.deleteFile();
        if (! mux.ok)
            return fail(mux.error);

        report(1.0);
        result.ok = true;
        result.description = mux.description + note + ", sound from " + source.getFileName();
        return result;
    }
}
