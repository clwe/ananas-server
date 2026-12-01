#ifndef SPEAKERTEST_H
#define SPEAKERTEST_H

#include "RenderLayout.h"

namespace ananas::WFS
{
    /**
     * Checking the channel mapping by ear: pink noise on one speaker at a
     * time. The module makes it, after all rendering (teensy-audiosync
     * docs/firmware-handover-identify.md), so every speaker gets the same
     * level; the hardware volume sets how loud that is. Meanwhile, the server
     * sends silence.
     */
    struct SpeakerTestState
    {
        // The speaker being tested, by index in the layout; -1 if none.
        int speaker = -1;
        // Whether its module reports that it plays the noise.
        bool isPlaying = false;
        // Why the last test ended by itself; empty if it didn't.
        juce::String problem;
    };

    // Why this speaker can't be tested, for the user; empty if it can.
    juce::String findSpeakerTestProblem(const Speaker &speaker, const std::vector<ModuleList::Entry> &modules);

    // What to tell one module with /identify.
    struct IdentifyMessage
    {
        static constexpr int Normal = -1;
        static constexpr int Silent = -2;

        juce::String moduleIp;
        // An output, Normal or Silent.
        int state = Normal;
        float levelDb = -20.f;
        // 0 for none. Subwoofers get the full range too: with only the bass,
        // they are hard to hear.
        float lowpassHz = 0.f;
    };

    /**
     * Decides what to send to which modules: at once when it changes, every
     * RefreshIntervalMs during a test (they end it by themselves otherwise),
     * and afterwards until they report that they're back to normal.
     */
    class IdentifySender
    {
    public:
        static constexpr juce::uint32 RefreshIntervalMs{1000};
        static constexpr juce::uint32 ResendIntervalMs{700};

        /**
         * @param speaker The speaker to play on; nullptr if there's no test.
         */
        std::vector<IdentifyMessage> getMessages(const std::vector<ModuleList::Entry> &modules, const Speaker *speaker,
                                                 juce::uint32 nowMs);

    private:
        struct Sent
        {
            int state;
            juce::uint32 timeMs;
        };

        std::map<juce::String, Sent> sent;
    };

    // Whether the speaker's module reports that it plays on it.
    bool isIdentifying(const Speaker &speaker, const std::vector<ModuleList::Entry> &modules);
}

#endif //SPEAKERTEST_H
