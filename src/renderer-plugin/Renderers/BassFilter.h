#ifndef BASSFILTER_H
#define BASSFILTER_H

#include <juce_audio_basics/juce_audio_basics.h>
#include "../BassManagement.h"

namespace ananas::Ambisonics
{
    // A second-order section, transposed direct form II.
    struct Biquad
    {
        // Butterworth has q = 1/sqrt(2); two with q = 1/2 and one pole pair
        // each make up the Linkwitz-Riley filters.
        static Biquad lowpass(double sampleRate, double frequency, double q);

        static Biquad highpass(double sampleRate, double frequency, double q);

        float process(const float x)
        {
            const auto y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return static_cast<float>(y);
        }

        double b0 = 1., b1 = 0., b2 = 0., a1 = 0., a2 = 0.;
        double s1 = 0., s2 = 0.;
    };

    /**
     * The sub feed, and what goes with it, for Ambisonics modules on speaker
     * protocol 3 (teensy-audiosync docs/firmware-handover-subwoofers.md):
     * fills the channel after the Ambisonic ones with the lowpassed W, and
     * delays or highpasses the Ambisonic channels as the filter model needs.
     *
     * Settings can change at any time; the output fades out and in, as the
     * latency may differ.
     */
    class BassFilter
    {
    public:
        // Not while processing.
        void prepare(double sampleRate, int samplesPerBlock, int numAmbisonicChannels);

        // Any thread but the audio thread.
        void setSettings(const WFS::BassFilterSettings &newSettings);

        // Audio thread. `stream` has one channel more than announced in
        // prepare(), overwritten here.
        void process(juce::AudioBuffer<float> &stream);

        /**
         * Linear-phase lowpass, -6 dB at the crossover: a Hann-windowed sinc,
         * 2 * delaySamples + 1 taps, gain 1 at DC.
         */
        static std::vector<float> designLinearPhase(double sampleRate, double crossoverHz, int delaySamples);

    private:
        // Everything that depends on the settings, replaced as a whole.
        struct Config
        {
            WFS::BassFilterSettings settings;
            // Linear phase: the FIR, and half its length.
            std::vector<float> taps;
            int delay = 0;
            std::vector<Biquad> lowpass;
            // Per channel, one after the other.
            std::vector<Biquad> highpass;
            // The sub is inverted, so it adds up with the highpassed mains.
            float subGain = 1.f;
            // Linear phase, per channel: past input, then the current block.
            juce::AudioBuffer<float> history;
        };

        [[nodiscard]] std::unique_ptr<Config> createConfig(const WFS::BassFilterSettings &s) const;

        void processChunk(juce::AudioBuffer<float> &stream, int start, int numSamples);

        // The FIR's output for what's in the history of one channel.
        void convolve(int channel, float *output, int numSamples);

        // Guards settings and the creation of configs.
        juce::CriticalSection settingsLock;
        WFS::BassFilterSettings settings;
        double fs = 0.;
        int blockSize = 0;
        int numChannels = 0;

        // `pending` is handed over to the audio thread, which leaves the old
        // config in its place, to be freed by the next change.
        juce::SpinLock pendingLock;
        std::unique_ptr<Config> pending;
        std::atomic<bool> hasPending{false};

        // Audio thread.
        std::unique_ptr<Config> current;
        std::vector<float> scratch;
        float fadeGain = 1.f;
        // Silent samples left after a change, while the delay fills up.
        int numSilent = 0;
    };

    /**
     * Delays a stream, to stay aligned with one that goes through a
     * BassFilter. A change of the delay fades out and in.
     */
    class StreamDelay
    {
    public:
        static constexpr double MaxSeconds = .05;

        void prepare(double sampleRate, int numChannels);

        // Any thread.
        void setDelaySeconds(double seconds);

        void process(juce::AudioBuffer<float> &stream);

    private:
        double fs = 0.;
        std::atomic<float> wantedSeconds{0.f};
        juce::AudioBuffer<float> ring;
        int writeIndex = 0;
        int delay = 0;
        float fadeGain = 1.f;
    };
}

#endif //BASSFILTER_H
