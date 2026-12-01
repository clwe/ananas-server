#ifndef AMBISONICSRENDERER_H
#define AMBISONICSRENDERER_H

#include <juce_audio_processors/juce_audio_processors.h>
#include "Renderer.h"
#include "AmbisonicsControlMessenger.h"
#include "DistanceFilter.h"
#include "BassFilter.h"
#include "../WFSUtils.h"

namespace ananas::Ambisonics
{
    /**
     * Ambisonics: encodes the sources, as seen from the listening point and
     * with their distance cues (see DistanceFilter), to an Ambisonic signal (or passes one through from the host), which the
     * modules decode for their own speakers. Sends the modules the listener
     * position and the reference radius.
     */
    class AmbisonicsRenderer final : public Rendering::Renderer,
                                     juce::Timer
    {
    public:
        /**
         * @param firstPassThroughChannel First input channel of the
         * pass-through (Ambisonics in) bus.
         */
        AmbisonicsRenderer(juce::AudioProcessorValueTreeState &apvts, int firstPassThroughChannel);

        ~AmbisonicsRenderer() override;

        [[nodiscard]] bool drivesModule(::ananas::Utils::FirmwareType firmwareType) const override;

        [[nodiscard]] Server::StreamConfig getStreamConfig() const override;

        void prepare(double sampleRate, int samplesPerBlock) override;

        void process(const juce::AudioBuffer<float> &input, juce::AudioBuffer<float> &stream) override;

        // Subwoofers on speaker protocol 3 play the sub feed, not W.
        void processTestSignal(juce::AudioBuffer<float> &stream) override;

        void layoutChanged(const WFS::RenderLayout &layout) override;

        void modulesChanged() override;

        /**
         * Largest distance from the listener to any of the speakers, in 3-D:
         * the listener is in the plane z = 0, the speakers at `heights` (in
         * the same order as `speakers`; missing heights count as 0).
         * @return -1 if there are no speakers.
         */
        static float computeRmax(juce::Point<float> listener, const std::vector<juce::Point<float>> &speakers,
                                 const std::vector<float> &heights = {});

        /**
         * Azimuth of a source as seen from the listener, in radians,
         * counter-clockwise from the front. Both in metres in the array's
         * frame; Ambisonic front is the array's +y, left is its -x.
         */
        static float computeAzimuth(juce::Point<float> source, juce::Point<float> listener);

        /**
         * Distance of a source at height z (metres) from the listener, who
         * is at height 0, in 3-D.
         */
        static float computeDistance(juce::Point<float> source, float z, juce::Point<float> listener);

        /**
         * Elevation of a source at height z (metres) as seen from the
         * listener, who is at height 0, in radians, up positive.
         */
        static float computeElevation(juce::Point<float> source, float z, juce::Point<float> listener);

    private:
        static constexpr size_t NumChannels{WFS::Constants::NumAmbisonicChannels};
        static constexpr int NumStreamChannels{static_cast<int>(WFS::Constants::NumAmbisonicsStreamChannels)};
        static constexpr size_t NumSources{WFS::Constants::NumSources};

        // Sends control messages that changed (or all, after module
        // changes), at most ControlMessageRateHz times per second.
        void timerCallback() override;

        static constexpr int ControlMessageRateHz{30};

        // The Ambisonic channels, encoded or passed through.
        void encode(const juce::AudioBuffer<float> &input, juce::AudioBuffer<float> &stream);

        [[nodiscard]] juce::Point<float> getListenerMetres() const;

        void sendControlMessages(bool force);

        juce::AudioProcessorValueTreeState &state;
        const int passThroughChannelOffset;
        ControlMessenger controlMessenger;
        WFS::AtomicSourceArea sourceArea;
        // Message thread only.
        std::vector<juce::Point<float>> speakerPositions;
        std::vector<float> speakerHeights;
        bool shouldResendControlMessages{false};
        // Audio thread only: the gains used at the end of the previous block.
        std::array<std::array<float, NumChannels>, NumSources> gains{};
        // Audio thread only (prepared before): one per source, and a source
        // signal after its filter.
        std::array<DistanceFilter, NumSources> distanceFilters;
        juce::AudioBuffer<float> sourceBuffer;
        BassFilter bassFilter;
        // Only for the test signal of subs.
        BassFilter testFilter;
    };
}

#endif //AMBISONICSRENDERER_H
