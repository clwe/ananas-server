#include "BassFilter.h"

namespace ananas::Ambisonics
{
    namespace
    {
        constexpr double FadeSeconds = .02;

        // One step of a linear fade towards 1 or 0.
        float fadeStep(const float gain, const bool in, const float step)
        {
            return in ? juce::jmin(1.f, gain + step) : juce::jmax(0.f, gain - step);
        }

        std::vector<Biquad> linkwitzRiley(const WFS::BassFilterModel model, const bool highpass,
                                          const double fs, const double frequency)
        {
            const auto make = [&](const double q)
            {
                return highpass ? Biquad::highpass(fs, frequency, q) : Biquad::lowpass(fs, frequency, q);
            };
            if (model == WFS::BassFilterModel::linkwitzRiley2) return {make(.5)};
            const auto butterworth = make(juce::MathConstants<double>::sqrt2 / 2.);
            return {butterworth, butterworth};
        }
    }

    Biquad Biquad::lowpass(const double sampleRate, const double frequency, const double q)
    {
        const auto k = std::tan(juce::MathConstants<double>::pi * frequency / sampleRate);
        const auto n = 1. / (1. + k / q + k * k);
        Biquad b;
        b.b0 = k * k * n;
        b.b1 = 2. * b.b0;
        b.b2 = b.b0;
        b.a1 = 2. * (k * k - 1.) * n;
        b.a2 = (1. - k / q + k * k) * n;
        return b;
    }

    Biquad Biquad::highpass(const double sampleRate, const double frequency, const double q)
    {
        auto b = lowpass(sampleRate, frequency, q);
        const auto k = std::tan(juce::MathConstants<double>::pi * frequency / sampleRate);
        b.b0 = 1. / (1. + k / q + k * k);
        b.b1 = -2. * b.b0;
        b.b2 = b.b0;
        return b;
    }

    std::vector<float> BassFilter::designLinearPhase(const double sampleRate, const double crossoverHz, const int delaySamples)
    {
        constexpr auto pi = juce::MathConstants<double>::pi;
        const auto size = 2 * delaySamples + 1;

        // Windowed sinc with the given cutoff, normalised to gain 1 at DC.
        const auto design = [&](const double cutoff)
        {
            std::vector<double> h(static_cast<size_t>(size));
            auto sum = 0.;
            for (int n = 0; n < size; ++n) {
                const auto t = static_cast<double>(n - delaySamples);
                const auto x = 2. * pi * cutoff * t / sampleRate;
                const auto window = size > 1 ? .5 - .5 * std::cos(2. * pi * n / (size - 1)) : 1.;
                auto &value = h[static_cast<size_t>(n)];
                value = (n == delaySamples ? 1. : std::sin(x) / x) * window;
                sum += value;
            }
            for (auto &v: h) v /= sum;
            return h;
        };
        const auto gainAtCrossover = [&](const std::vector<double> &h)
        {
            auto gain = 0.;
            for (int n = 0; n < size; ++n) {
                gain += h[static_cast<size_t>(n)] * std::cos(2. * pi * crossoverHz * (n - delaySamples) / sampleRate);
            }
            return gain;
        };

        // The window lowers the gain at the cutoff; find the cutoff that
        // gives -6 dB at the crossover.
        auto low = 1e-3 * crossoverHz, high = 1.5 * crossoverHz;
        for (int i = 0; i < 24; ++i) {
            const auto middle = .5 * (low + high);
            (gainAtCrossover(design(middle)) > .5 ? high : low) = middle;
        }

        const auto h = design(low);
        return {h.begin(), h.end()};
    }

    void BassFilter::prepare(const double sampleRate, const int samplesPerBlock, const int numAmbisonicChannels)
    {
        const juce::ScopedLock sl{settingsLock};
        fs = sampleRate;
        blockSize = juce::jmax(1, samplesPerBlock);
        numChannels = numAmbisonicChannels;
        scratch.assign(static_cast<size_t>(blockSize), 0.f);

        const juce::SpinLock::ScopedLockType pl{pendingLock};
        current = createConfig(settings);
        pending.reset();
        hasPending = false;
        fadeGain = 1.f;
        numSilent = 0;
    }

    void BassFilter::setSettings(const WFS::BassFilterSettings &newSettings)
    {
        const juce::ScopedLock sl{settingsLock};
        if (newSettings == settings) return;
        settings = newSettings;
        if (fs <= 0.) return; // prepare() creates it

        auto config = createConfig(settings);
        {
            const juce::SpinLock::ScopedLockType pl{pendingLock};
            std::swap(pending, config);
            hasPending = true;
        }
        // The config that was there before is freed here.
    }

    std::unique_ptr<BassFilter::Config> BassFilter::createConfig(const WFS::BassFilterSettings &s) const
    {
        auto config = std::make_unique<Config>();
        config->settings = s;
        if (!s.isActive) return config;

        if (s.model == WFS::BassFilterModel::linearPhase) {
            config->delay = juce::roundToInt(s.getLatencySeconds() * fs);
            config->taps = designLinearPhase(fs, s.crossoverHz, config->delay);
            config->history.setSize(numChannels, 2 * config->delay + blockSize);
            config->history.clear();
            return config;
        }

        config->lowpass = linkwitzRiley(s.model, false, fs, s.crossoverHz);
        if (s.highpass) {
            const auto sections = linkwitzRiley(s.model, true, fs, s.crossoverHz);
            for (int ch = 0; ch < numChannels; ++ch) {
                config->highpass.insert(config->highpass.end(), sections.begin(), sections.end());
            }
            // Low- and highpass of LR2 are in opposite phase.
            if (s.model == WFS::BassFilterModel::linkwitzRiley2) config->subGain = -1.f;
        }
        return config;
    }

    void BassFilter::process(juce::AudioBuffer<float> &stream)
    {
        if (current == nullptr || stream.getNumChannels() <= numChannels) return;

        juce::ScopedNoDenormals noDenormals;

        const auto numSamples = stream.getNumSamples();
        const auto step = static_cast<float>(1. / (FadeSeconds * fs));

        for (int start = 0; start < numSamples; start += blockSize) {
            const auto n = juce::jmin(blockSize, numSamples - start);

            if (hasPending.load() && fadeGain <= 0.f) {
                if (const juce::SpinLock::ScopedTryLockType pl{pendingLock}; pl.isLocked()) {
                    std::swap(current, pending);
                    hasPending = false;
                    numSilent = current->delay;
                }
            }

            processChunk(stream, start, n);

            const auto fadeIn = !hasPending.load();
            if (fadeIn && fadeGain >= 1.f) continue;

            for (int i = 0; i < n; ++i) {
                if (fadeIn && numSilent > 0) --numSilent;
                else fadeGain = fadeStep(fadeGain, fadeIn, step);
                for (int ch = 0; ch < stream.getNumChannels(); ++ch) {
                    stream.getWritePointer(ch, start)[i] *= fadeGain;
                }
            }
        }
    }

    void BassFilter::convolve(const int channel, float *output, const int numSamples)
    {
        // The FIR is symmetrical, so its direction doesn't matter.
        juce::FloatVectorOperations::clear(output, numSamples);
        const auto *input = current->history.getReadPointer(channel);
        for (size_t k = 0; k < current->taps.size(); ++k) {
            juce::FloatVectorOperations::addWithMultiply(output, input + k, current->taps[k], numSamples);
        }
    }

    void BassFilter::processChunk(juce::AudioBuffer<float> &stream, const int start, const int numSamples)
    {
        auto &c = *current;
        auto *sub = stream.getWritePointer(numChannels, start);

        if (!c.settings.isActive) {
            juce::FloatVectorOperations::clear(sub, numSamples);
            return;
        }

        if (c.settings.model == WFS::BassFilterModel::linearPhase) {
            const auto numPast = 2 * c.delay;
            for (int ch = 0; ch < numChannels; ++ch) {
                auto *samples = stream.getWritePointer(ch, start);
                auto *history = c.history.getWritePointer(ch);
                juce::FloatVectorOperations::copy(history + numPast, samples, numSamples);
                // Delayed by half the FIR's length.
                juce::FloatVectorOperations::copy(samples, history + c.delay, numSamples);

                if (ch == 0 || c.settings.highpass) {
                    convolve(ch, scratch.data(), numSamples);
                    if (ch == 0) juce::FloatVectorOperations::copy(sub, scratch.data(), numSamples);
                    // The complement: lowpass and highpass add up to the input.
                    if (c.settings.highpass) juce::FloatVectorOperations::subtract(samples, scratch.data(), numSamples);
                }
                std::memmove(history, history + numSamples, static_cast<size_t>(numPast) * sizeof(float));
            }
            return;
        }

        juce::FloatVectorOperations::copyWithMultiply(sub, stream.getReadPointer(0, start), c.subGain, numSamples);
        for (auto &section: c.lowpass) {
            for (int i = 0; i < numSamples; ++i) sub[i] = section.process(sub[i]);
        }

        if (c.highpass.empty()) return;
        const auto numSections = c.highpass.size() / static_cast<size_t>(numChannels);
        for (int ch = 0; ch < numChannels; ++ch) {
            auto *samples = stream.getWritePointer(ch, start);
            for (size_t s = 0; s < numSections; ++s) {
                auto &section = c.highpass[static_cast<size_t>(ch) * numSections + s];
                for (int i = 0; i < numSamples; ++i) samples[i] = section.process(samples[i]);
            }
        }
    }

    //==========================================================================

    void StreamDelay::prepare(const double sampleRate, const int numChannels)
    {
        fs = sampleRate;
        ring.setSize(numChannels, juce::roundToInt(MaxSeconds * fs) + 1);
        ring.clear();
        writeIndex = 0;
        delay = juce::roundToInt(wantedSeconds.load() * fs);
        fadeGain = 1.f;
    }

    void StreamDelay::setDelaySeconds(const double seconds)
    {
        wantedSeconds = static_cast<float>(juce::jlimit(0., MaxSeconds, seconds));
    }

    void StreamDelay::process(juce::AudioBuffer<float> &stream)
    {
        if (fs <= 0.) return;

        const auto wanted = juce::roundToInt(wantedSeconds.load() * fs);
        const auto step = static_cast<float>(1. / (FadeSeconds * fs));
        const auto size = ring.getNumSamples();
        const auto channels = juce::jmin(stream.getNumChannels(), ring.getNumChannels());

        for (int i = 0; i < stream.getNumSamples(); ++i) {
            if (delay != wanted && fadeGain <= 0.f) delay = wanted;
            fadeGain = fadeStep(fadeGain, delay == wanted, step);

            const auto readIndex = (writeIndex - delay + size) % size;
            for (int ch = 0; ch < channels; ++ch) {
                auto *samples = stream.getWritePointer(ch);
                auto *line = ring.getWritePointer(ch);
                line[writeIndex] = samples[i];
                samples[i] = line[readIndex] * fadeGain;
            }
            writeIndex = (writeIndex + 1) % size;
        }
    }
}
