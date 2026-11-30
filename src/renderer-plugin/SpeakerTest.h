#ifndef SPEAKERTEST_H
#define SPEAKERTEST_H

#include "RenderLayout.h"

namespace ananas::WFS
{
    /**
     * Checking the channel mapping by ear: noise on one speaker at a time.
     *
     * Modules decode their streams themselves, so the server can't address a
     * single output in the audio. Instead, it plays noise on channel 0 of the
     * stream and mutes every other output with the gain in /ss/<j>. That needs
     * speaker protocol 1.
     */
    struct SpeakerTestState
    {
        // The speaker being tested, by index in the layout; -1 if none.
        int speaker = -1;
        // Whether the noise plays; until then, waiting for the modules to
        // confirm that the other outputs are muted.
        bool isPlaying = false;
        // Why the last test ended by itself; empty if it didn't.
        juce::String problem;
    };

    // Why this speaker can't be tested, for the user; empty if it can.
    juce::String findSpeakerTestProblem(const Speaker &speaker, const std::vector<ModuleList::Entry> &modules);

    // Whether modules of these types play the same audio stream.
    bool shareStream(::ananas::Utils::FirmwareType a, ::ananas::Utils::FirmwareType b);

    /**
     * Mutes all outputs except the given one; an empty module IP mutes all.
     *
     * An output of a WFS module is also placed 1 m from the first source (the
     * one that carries the noise), on the side where secondary source
     * selection lets it play, so its level doesn't depend on the source.
     */
    void applySpeakerTest(std::map<juce::String, std::vector<OutputGeometry>> &moduleOutputs,
                          const juce::String &moduleIp, int output,
                          ::ananas::Utils::FirmwareType type, juce::Point<float> firstSource);
}

#endif //SPEAKERTEST_H
