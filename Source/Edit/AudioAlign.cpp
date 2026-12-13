#include "AudioAlign.h"

#include <juce_dsp/juce_dsp.h>
#include <algorithm>
#include <complex>

namespace AudioAlign
{
    namespace
    {
        constexpr double workRate = 4000.0;
        constexpr double maxTakeSeconds = 60.0;
        constexpr double maxOtherSeconds = 30.0 * 60.0;

        /** Mono, averaged down to workRate (the averaging is the low-pass), DC removed. */
        std::vector<float> reduce(const juce::AudioBuffer<float>& in, double rate, double maxSeconds)
        {
            const auto step = rate / workRate;
            const auto inLength = juce::jmin((juce::int64) in.getNumSamples(), (juce::int64) (maxSeconds * rate));
            const auto outLength = (size_t) ((double) inLength / step);
            std::vector<float> out(outLength, 0.0f);
            const auto channels = juce::jmax(1, in.getNumChannels());

            for (size_t i = 0; i < outLength; ++i)
            {
                const auto from = (int) ((double) i * step);
                const auto to = juce::jmin((int) inLength, juce::jmax(from + 1, (int) ((double) (i + 1) * step)));
                double sum = 0.0;
                for (int ch = 0; ch < in.getNumChannels(); ++ch)
                {
                    const auto* data = in.getReadPointer(ch);
                    for (int k = from; k < to; ++k)
                        sum += data[k];
                }
                out[i] = (float) (sum / (double) ((to - from) * channels));
            }

            double mean = 0.0;
            for (auto v : out) mean += v;
            mean /= (double) std::max<size_t>(1, out.size());  // juce::jmax<size_t> fails on macOS: juce_dsp's SIMD jmax gets instantiated
            for (auto& v : out) v -= (float) mean;
            return out;
        }
    }

    Match find(const juce::AudioBuffer<float>& take, double takeRate,
               const juce::AudioBuffer<float>& other, double otherRate)
    {
        Match m;
        if (takeRate <= 0.0 || otherRate <= 0.0 || take.getNumSamples() == 0 || other.getNumSamples() == 0)
        {
            m.error = "no audio to match";
            return m;
        }

        const auto a = reduce(take, takeRate, maxTakeSeconds);
        const auto b = reduce(other, otherRate, maxOtherSeconds);
        if (a.size() < (size_t) workRate || b.size() < (size_t) workRate)
        {
            m.error = "less than a second of audio";
            return m;
        }

        // Linear cross-correlation through one FFT size that holds both without wrapping.
        int order = 1;
        while ((size_t) 1 << order < a.size() + b.size())
            ++order;
        const auto n = (size_t) 1 << order;
        if (order > 24)
        {
            m.error = "the audio is too long to match";
            return m;
        }

        juce::dsp::FFT fft(order);
        using C = juce::dsp::Complex<float>;
        std::vector<C> fa(n), fb(n), sa(n), sb(n);
        for (size_t i = 0; i < a.size(); ++i) sa[i] = C(a[i], 0.0f);
        for (size_t i = 0; i < b.size(); ++i) sb[i] = C(b[i], 0.0f);
        fft.perform(sa.data(), fa.data(), false);
        fft.perform(sb.data(), fb.data(), false);
        for (size_t i = 0; i < n; ++i)
            fb[i] = fb[i] * std::conj(fa[i]);
        fft.perform(fb.data(), sb.data(), true);   // sb[k] ~ sum_t b[t + k] * a[t], k < 0 wrapped to n + k

        // Normalise by the energy of the part of b under a at each lag, so loud passages do not win.
        std::vector<double> energy(b.size() + 1, 0.0);
        for (size_t i = 0; i < b.size(); ++i)
            energy[i + 1] = energy[i] + (double) b[i] * b[i];

        auto score = [&](long long lag)
        {
            const auto from = (long long) juce::jlimit<long long>(0, (long long) b.size(), lag);
            const auto to = (long long) juce::jlimit<long long>(0, (long long) b.size(), lag + (long long) a.size());
            const auto e = energy[(size_t) to] - energy[(size_t) from];
            if (e <= 0.0 || to - from < (long long) workRate / 2)
                return 0.0;
            const auto raw = (double) sb[(size_t) (lag >= 0 ? lag : (long long) n + lag)].real();
            return raw / std::sqrt(e);
        };

        long long best = 0;
        double bestScore = -1.0e300;
        for (long long lag = -(long long) a.size() + (long long) workRate / 2; lag < (long long) b.size(); ++lag)
        {
            const auto s = score(lag);
            if (s > bestScore)
            {
                bestScore = s;
                best = lag;
            }
        }

        // The correlation coefficient at the best lag, computed directly (the FFT's scale does not matter).
        double dot = 0.0, eb = 0.0, ea = 0.0;
        for (size_t t = 0; t < a.size(); ++t)
        {
            const auto j = (long long) t + best;
            if (j < 0 || j >= (long long) b.size())
                continue;
            dot += (double) a[t] * b[(size_t) j];
            ea += (double) a[t] * a[t];
            eb += (double) b[(size_t) j] * b[(size_t) j];
        }

        m.found = ea > 0.0 && eb > 0.0;
        m.seconds = (double) best / workRate;
        m.correlation = m.found ? dot / std::sqrt(ea * eb) : 0.0;
        if (! m.found)
            m.error = "the audio is silent";
        return m;
    }
}
