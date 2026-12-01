#include <BassManagement.h>
#include <CustomLayout.h>
#include <LayoutCheck.h>
#include <LayoutFile.h>
#include <RenderLayout.h>
#include <WFSUtils.h>

using namespace ananas::WFS;

class BassManagementTests final : public juce::UnitTest
{
public:
    BassManagementTests() : UnitTest("BassManagement", "Renderer") {}

    void runTest() override
    {
        using Type = ananas::Utils::FirmwareType;

        const auto module = [](const juce::String &ip, const int protocol, const Type type = Type::ambisonicsModule,
                               const bool connected = true)
        {
            ananas::ModuleInfo info;
            info.numSpeakers = 4;
            info.firmwareType = type;
            info.speakerProtocol = protocol;
            return ananas::ModuleList::Entry{ip, info, connected};
        };
        const auto speaker = [](const float x, const juce::String &ip, const int output, const bool isSub)
        {
            Speaker s;
            s.position = {x, 0.f};
            s.moduleIp = ip;
            s.output = output;
            s.role = isSub ? SpeakerRole::subwoofer : SpeakerRole::fullRange;
            return s;
        };
        const auto layoutOf = [](std::vector<Speaker> speakers)
        {
            SpeakerLayout l;
            l.setSpeakers(std::move(speakers));
            return l;
        };
        // Three mains and a sub.
        const auto layout = layoutOf({speaker(0.f, "a", 0, false), speaker(1.f, "a", 1, false),
                                      speaker(2.f, "a", 2, false), speaker(3.f, "a", 3, true)});

        beginTest("Gain per sub: its share of the mains, level, master, and limit");
        {
            // The constant in the firmware's generated decoder (order 4).
            expectWithinAbsoluteError(BassManagement::getDecoderGainOfW(4), .07640345f, 1e-6f);
            const auto w = BassManagement::getDecoderGainOfW(Constants::AmbisonicOrder);

            BassManagement b;
            expectWithinAbsoluteError(b.getSubGain(22, 2), 11.f * w, 1e-5f);
            expectWithinAbsoluteError(b.getSubGain(0, 2), 1.f, 1e-5f);
            expectWithinAbsoluteError(b.getSubGain(1000, 1), 16.f, 1e-5f);
            b.masterLevelDb = -20.f;
            expectWithinAbsoluteError(b.getMainGain(), .1f, 1e-5f);
            expectWithinAbsoluteError(b.getSubGain(22, 2), 1.1f * w, 1e-5f);
            b.subLevelDb = -20.f;
            expectWithinAbsoluteError(b.getSubGain(22, 2), .11f * w, 1e-5f);
        }

        beginTest("A sub on protocol 2 gets its role, gain and lowpass; the mains the highpass");
        {
            BassManagement b;
            b.crossoverHz = 80.f;
            b.masterLevelDb = -20.f;
            const auto outputs = RenderLayout::compute(layout, {module("a", 2)}, b).moduleOutputs.at("a");
            expect(outputs[3].role == SpeakerRole::subwoofer);
            expectWithinAbsoluteError(outputs[3].gain, .3f * BassManagement::getDecoderGainOfW(Constants::AmbisonicOrder), 1e-5f);
            expectWithinAbsoluteError(outputs[3].crossoverHz, 80.f, 1e-5f);
            expect(outputs[0].role == SpeakerRole::fullRange);
            expectWithinAbsoluteError(outputs[0].gain, .1f, 1e-5f);
            expectWithinAbsoluteError(outputs[0].crossoverHz, 80.f, 1e-5f);

            b.highpassMains = false;
            const auto unfiltered = RenderLayout::compute(layout, {module("a", 2)}, b).moduleOutputs.at("a");
            expectWithinAbsoluteError(unfiltered[0].crossoverHz, 0.f, 1e-5f);
            expectWithinAbsoluteError(unfiltered[3].crossoverHz, 80.f, 1e-5f);
        }

        beginTest("Without a sub that plays as one, nothing is filtered or scaled");
        {
            BassManagement b;
            b.masterLevelDb = -20.f;
            for (const auto &m: {module("a", 1), module("a", 2, Type::wfsModule),
                                 module("a", 2, Type::ambisonicsModule, false)}) {
                const auto outputs = RenderLayout::compute(layout, {m}, b).moduleOutputs.at("a");
                for (const auto &o: outputs) {
                    expect(o.role == SpeakerRole::fullRange);
                    expectWithinAbsoluteError(o.gain, 1.f, 1e-5f);
                    expectWithinAbsoluteError(o.crossoverHz, 0.f, 1e-5f);
                }
            }
        }

        beginTest("Subs are counted over all modules; rmax includes them");
        {
            const auto two = layoutOf({speaker(0.f, "a", 0, false), speaker(1.f, "a", 1, false),
                                       speaker(2.f, "b", 0, false), speaker(3.f, "b", 1, false),
                                       speaker(4.f, "a", 2, true), speaker(5.f, "b", 2, true)});
            const auto r = RenderLayout::compute(two, {module("a", 2), module("b", 2)});
            expectWithinAbsoluteError(r.moduleOutputs.at("a")[2].gain, 2.f * BassManagement::getDecoderGainOfW(Constants::AmbisonicOrder), 1e-5f);
            expectEquals(static_cast<int>(r.getSpeakers(Type::ambisonicsModule).size()), 6);

            // The other sub's module is gone: same gain.
            const auto one = RenderLayout::compute(two, {module("a", 2), module("b", 2, Type::ambisonicsModule, false)});
            expectWithinAbsoluteError(one.moduleOutputs.at("a")[2].gain, 2.f * BassManagement::getDecoderGainOfW(Constants::AmbisonicOrder), 1e-5f);
        }

        beginTest("A sub warns on modules that play it full-range");
        {
            const auto count = [&](const ananas::ModuleList::Entry &m)
            {
                const auto problems = checkLayout(layout, {m});
                return static_cast<int>(std::count_if(problems.begin(), problems.end(), [](const LayoutProblem &p)
                {
                    return p.type == LayoutProblem::Type::subwooferNotSupported && p.speakerIndex == 3;
                }));
            };
            expectEquals(count(module("a", 2)), 0);
            expectEquals(count(module("a", 1)), 1);
            expectEquals(count(module("a", 2, Type::wfsModule)), 1);
        }

        beginTest("Subs are exempt from the WFS direction and height checks, and may be under a speaker");
        {
            auto sub = speaker(0.f, "a", 1, true);
            sub.position = {0.f, -3.f};
            sub.z = -1.f;
            sub.facing = {0.f, 0.f, 1.f};
            auto main = speaker(0.f, "ambi", 0, false);
            main.position = sub.position;
            for (const auto &p: checkLayout(layoutOf({sub, main}), {module("a", 1, Type::wfsModule), module("ambi", 2)})) {
                expect(p.type != LayoutProblem::Type::wfsSpeakerOffArrayLine);
                expect(p.type != LayoutProblem::Type::wfsSpeakerNotHorizontal);
                expect(p.type != LayoutProblem::Type::wfsHeightIgnored);
                expect(p.type != LayoutProblem::Type::samePosition);
            }
        }

        beginTest("The role is saved in layout files and projects");
        {
            const auto file = LayoutFile::fromJson(LayoutFile::toJson(layout));
            expect(file.wasLoaded());
            expect(file.speakers == layout.getSpeakers());
            expect(!LayoutFile::fromJson(R"({"format": "ananas-speaker-layout", "version": 1,
                                            "speakers": [{"x": 0, "y": 0, "role": "tweeter"}]})").wasLoaded());

            CustomLayout custom;
            custom.setSpeakers(layout.getSpeakers());
            custom.setRole(0, SpeakerRole::subwoofer);
            CustomLayout restored;
            restored.fromValueTree(custom.toValueTree());
            expect(restored.getLayout().getSpeakers() == custom.getLayout().getSpeakers());
            expect(restored.getLayout().getSpeakers()[0].role == SpeakerRole::subwoofer);
        }

        beginTest("Settings stay in range, and are saved");
        {
            BassManagementSetup setup;
            setup.set({5000.f, false, 100.f, 10.f});
            expect(setup.get() == BassManagement{500.f, false, 12.f, 0.f});
            BassManagementSetup restored;
            restored.fromValueTree(setup.toValueTree());
            expect(restored.get() == setup.get());
        }
    }
};

static BassManagementTests bassManagementTests;
