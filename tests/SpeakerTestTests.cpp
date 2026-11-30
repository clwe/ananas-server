#include <SpeakerTest.h>

class SpeakerTestTests final : public juce::UnitTest
{
public:
    SpeakerTestTests() : UnitTest("SpeakerTest", "Renderer") {}

    void runTest() override
    {
        using namespace ananas::WFS;
        using Type = ananas::Utils::FirmwareType;

        const auto makeModule = [](const juce::String &ip, const Type type, const int protocol, const bool connected)
        {
            ananas::ModuleInfo info;
            info.numSpeakers = 2;
            info.firmwareType = type;
            info.speakerProtocol = protocol;
            return ananas::ModuleList::Entry{ip, info, connected};
        };

        Speaker speaker;
        speaker.moduleIp = "a";
        speaker.output = 1;
        const auto ambi = makeModule("a", Type::ambisonicsModule, 1, true);

        beginTest("Only speakers on a connected module's existing output can be tested");
        {
            expect(findSpeakerTestProblem(speaker, {ambi}).isEmpty());
            expect(findSpeakerTestProblem(speaker, {}).isNotEmpty());
            expect(findSpeakerTestProblem(speaker, {makeModule("a", Type::ambisonicsModule, 1, false)}).isNotEmpty());

            auto noModule = speaker;
            noModule.moduleIp = {};
            expect(findSpeakerTestProblem(noModule, {ambi}).isNotEmpty());
            auto noOutput = speaker;
            noOutput.output = 2;
            expect(findSpeakerTestProblem(noOutput, {ambi}).isNotEmpty());
        }

        beginTest("Connected modules that can't mute, on the same stream, prevent the test");
        {
            expect(findSpeakerTestProblem(speaker, {ambi, makeModule("b", Type::ambisonicsModule, 0, true)}).contains("b"));
            expect(findSpeakerTestProblem(speaker, {ambi, makeModule("b", Type::ambisonicsModule, 0, false)}).isEmpty());
            expect(findSpeakerTestProblem(speaker, {ambi, makeModule("b", Type::wfsModule, 0, true)}).isEmpty());
        }

        const std::map<juce::String, std::vector<OutputGeometry>> outputs{
            {"a", {{{1.f, 2.f}, .5f, {}, true}, {{3.f, 4.f}, .5f, {}, true}}},
            {"b", {{{5.f, 6.f}, .5f, {}, true}}}
        };

        beginTest("All outputs but one are muted; Ambisonics positions are kept");
        {
            auto test = outputs;
            applySpeakerTest(test, "a", 1, Type::ambisonicsModule, {});
            expect(!test.at("a")[0].isUsed);
            expect(test.at("a")[1] == outputs.at("a")[1]);
            expect(!test.at("b")[0].isUsed);

            applySpeakerTest(test, {}, -1, Type::ambisonicsModule, {});
            expect(!test.at("a")[1].isUsed);
        }

        beginTest("A WFS speaker is on the side of the source where it plays, within range");
        {
            for (const auto sourceY: {-10.f, -.5f, 0.f, .5f, 10.f}) {
                auto test = outputs;
                applySpeakerTest(test, "b", 0, Type::wfsModule, {10.f, sourceY});
                const auto &o = test.at("b")[0];
                expect(o.isUsed);
                expect(o.facing == Direction{});
                // The firmware's condition, for a speaker facing -y.
                const auto y = o.position.y - sourceY;
                expect(sourceY > 0.f ? y < 0.f : y >= 0.f);
                expect(std::abs(o.position.y) <= Constants::MaxPositionMetres);
            }
        }
    }
};

static SpeakerTestTests speakerTestTests;
