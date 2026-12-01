#include <SpeakerTest.h>

class SpeakerTestTests final : public juce::UnitTest
{
public:
    SpeakerTestTests() : UnitTest("SpeakerTest", "Renderer") {}

    void runTest() override
    {
        using namespace ananas::WFS;

        const auto makeModule = [](const juce::String &ip, const int reported = 255, const int protocol = 1, const bool connected = true)
        {
            ananas::ModuleInfo info;
            info.numSpeakers = 8;
            info.identifyProtocol = protocol;
            info.identifyState = reported;
            return ananas::ModuleList::Entry{ip, info, connected};
        };

        Speaker speaker;
        speaker.moduleIp = "a";
        speaker.output = 1;

        beginTest("Only speakers on a connected, capable module's existing output can be tested");
        {
            expect(findSpeakerTestProblem(speaker, {makeModule("a")}).isEmpty());
            expect(findSpeakerTestProblem(speaker, {}).isNotEmpty());
            expect(findSpeakerTestProblem(speaker, {makeModule("a", 255, 1, false)}).isNotEmpty());
            expect(findSpeakerTestProblem(speaker, {makeModule("a", 0, 0)}).contains("too old"));
            // Other modules' firmware doesn't matter.
            expect(findSpeakerTestProblem(speaker, {makeModule("a"), makeModule("b", 0, 0)}).isEmpty());

            auto noModule = speaker;
            noModule.moduleIp = {};
            expect(findSpeakerTestProblem(noModule, {makeModule("a")}).isNotEmpty());
            auto noOutput = speaker;
            noOutput.output = 8;
            expect(findSpeakerTestProblem(noOutput, {makeModule("a")}).isNotEmpty());
        }

        beginTest("Noise on one module, silence on the others, repeated");
        {
            IdentifySender s;
            const BassManagement bass;
            expect(s.getMessages({makeModule("a"), makeModule("b")}, nullptr, bass, 0).empty());

            auto m = s.getMessages({makeModule("a"), makeModule("b"), makeModule("old", 0, 0), makeModule("gone", 255, 1, false)},
                                   &speaker, bass, 1000);
            expectEquals(static_cast<int>(m.size()), 2);
            expect(m[0].moduleIp == "a" && m[0].state == 1 && juce::exactlyEqual(m[0].lowpassHz, 0.f));
            expect(m[1].moduleIp == "b" && m[1].state == IdentifyMessage::Silent);

            // Not reported yet: again after 700 ms; refreshed every second then.
            expect(s.getMessages({makeModule("a"), makeModule("b", 254)}, &speaker, bass, 1600).empty());
            m = s.getMessages({makeModule("a"), makeModule("b", 254)}, &speaker, bass, 1700);
            expect(m.size() == 1 && m[0].moduleIp == "a");
            m = s.getMessages({makeModule("a", 1), makeModule("b", 254)}, &speaker, bass, 2000);
            expect(m.size() == 1 && m[0].moduleIp == "b");
            m = s.getMessages({makeModule("a", 1), makeModule("b", 254)}, &speaker, bass, 2700);
            expect(m.size() == 1 && m[0].moduleIp == "a");

            // Another output: at once.
            auto other = speaker;
            other.output = 5;
            m = s.getMessages({makeModule("a", 1), makeModule("b", 254)}, &other, bass, 2710);
            expect(m.size() == 1 && m[0].state == 5);

            // The end: to both at once, then until they report it, then no more.
            m = s.getMessages({makeModule("a", 5), makeModule("b", 254)}, nullptr, bass, 2800);
            expect(m.size() == 2 && m[0].state == IdentifyMessage::Normal && m[1].state == IdentifyMessage::Normal);
            m = s.getMessages({makeModule("a", 5), makeModule("b", 255)}, nullptr, bass, 3600);
            expect(m.size() == 1 && m[0].moduleIp == "a");
            for (juce::uint32 t = 4400; t < 60000; t += 500) {
                expect(s.getMessages({makeModule("a"), makeModule("b")}, nullptr, bass, t).empty());
            }
        }

        beginTest("A module left over from a test that wasn't ended is put back to normal");
        {
            IdentifySender s;
            const auto m = s.getMessages({makeModule("a", 3)}, nullptr, {}, 1000);
            expect(m.size() == 1 && m[0].state == IdentifyMessage::Normal);
        }

        beginTest("Subwoofers get the lowpass");
        {
            auto sub = speaker;
            sub.role = SpeakerRole::subwoofer;
            BassManagement bass;
            bass.crossoverHz = 80.f;
            IdentifySender s;
            auto m = s.getMessages({makeModule("a")}, &sub, bass, 0);
            expect(m.size() == 1 && juce::exactlyEqual(m[0].lowpassHz, 80.f));
            // A changed crossover goes out at once.
            bass.crossoverHz = 90.f;
            m = s.getMessages({makeModule("a", 1)}, &sub, bass, 10);
            expect(m.size() == 1 && juce::exactlyEqual(m[0].lowpassHz, 90.f));
        }

        beginTest("Playing is what the module reports");
        {
            expect(isIdentifying(speaker, {makeModule("a", 1)}));
            expect(!isIdentifying(speaker, {makeModule("a", 0)}));
            expect(!isIdentifying(speaker, {makeModule("a", 1, 0)}));
            expect(!isIdentifying(speaker, {makeModule("b", 1)}));
        }
    }
};

static SpeakerTestTests speakerTestTests;
