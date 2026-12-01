#ifndef SECONDARYSOURCEMESSENGER_H
#define SECONDARYSOURCEMESSENGER_H

#include <juce_graphics/juce_graphics.h>
#include <juce_osc/juce_osc.h>
#include "RenderLayout.h"
#include "SpeakerTest.h"

namespace ananas::WFS
{
    /**
     * Sends speaker (secondary source) positions unicast to individual
     * modules: /ss/<j>/x and /ss/<j>/y to modules on the legacy speaker
     * protocol, /ss/id and /ss/<j> (7 floats, on protocol 2 nine) to others
     * (teensy-audiosync docs/firmware-handover-speaker-geometry.md and
     * docs/firmware-handover-subwoofers.md).
     */
    class SecondarySourceMessenger final : public juce::OSCSender
    {
    public:
        SecondarySourceMessenger();

        /**
         * Send positions for speakers 0 … positions.size() - 1 of one module,
         * as a single OSC bundle.
         */
        bool sendPositions(const juce::String &moduleIP, const std::vector<juce::Point<float>> &positions);

        /**
         * Speaker protocol 1 and 2: send every output of one module as /ss/<j> with
         * x, y, z, facing (x, y, z) and gain (0 for unused outputs), on protocol 2
         * also role (1: subwoofer) and crossover (Hz),
         * plus /ss/id, as a single OSC bundle. `setId` must not be 0.
         */
        bool sendGeometry(const juce::String &moduleIP, juce::uint32 setId, const std::vector<OutputGeometry> &outputs,
                          int protocol);

        // The hardware volume, in dB (docs/firmware-handover-volume.md).
        bool sendVolume(const juce::String &moduleIP, float dB);

        // The test signal (docs/firmware-handover-identify.md).
        bool sendIdentify(const IdentifyMessage &message);

    private:
        bool sendBundle(const juce::String &moduleIP, const juce::OSCBundle &bundle);

        juce::DatagramSocket socket;
    };
}

#endif //SECONDARYSOURCEMESSENGER_H
