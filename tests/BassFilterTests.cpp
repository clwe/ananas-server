#include <Renderers/BassFilter.h>
#include <LayoutCheck.h>
#include <RenderLayout.h>
#include <chrono>
#include <complex>

using namespace ananas::WFS;
using ananas::Ambisonics::BassFilter;
using ananas::Ambisonics::StreamDelay;

namespace
{
    constexpr double Fs = 48000.;
    constexpr int Block = 256;
    constexpr int Channels = 25;

    // The response to an impulse on every Ambisonic channel, in blocks.
    juce::AudioBuffer<float> impulseResponse(BassFilter &filter, const int length = 1 << 14, const int block = Block)
    {
        juce::AudioBuffer<float> result(Channels + 1, length);
        result.clear();
        for (int ch = 0; ch < Channels; ++ch) result.setSample(ch, 0, 1.f);
        for (int start = 0; start < length; start += block) {
            juce::AudioBuffer<float> part(result.getArrayOfWritePointers(), Channels + 1, start,
                                          juce::jmin(block, length - start));
            filter.process(part);
        }
        return result;
    }

    std::complex<double> response(const juce::AudioBuffer<float> &b, const int channel, const double f)
    {
        std::complex<double> sum;
        for (int n = 0; n < b.getNumSamples(); ++n) {
            sum += static_cast<double>(b.getSample(channel, n))
                    * std::polar(1., -2. * juce::MathConstants<double>::pi * f * n / Fs);
        }
        return sum;
    }

    double toDb(const double gain) { return 20. * std::log10(gain + 1e-12); }
}

class BassFilterTests final : public juce::UnitTest
{
public:
    BassFilterTests() : UnitTest("BassFilter", "Renderer") {}

    void runTest() override
    {
        using Model = BassFilterModel;

        const auto make = [](BassFilter &f, const Model model, const bool highpass, const float crossover = 100.f)
        {
            f.setSettings({true, model, crossover, highpass});
            f.prepare(Fs, Block, Channels);
        };
        const std::vector<double> frequencies{20, 30, 50, 70, 100, 140, 200, 400, 1000, 5000};

        beginTest("-6 dB at the crossover, for every model");
        for (const auto model: {Model::linearPhase, Model::linkwitzRiley4, Model::linkwitzRiley2}) {
            for (const auto crossover: {50.f, 100.f, 200.f}) {
                BassFilter f;
                make(f, model, false, crossover);
                const auto h = impulseResponse(f);
                expectWithinAbsoluteError(toDb(std::abs(response(h, Channels, crossover))), -6.02, .1);
                expectWithinAbsoluteError(toDb(std::abs(response(h, Channels, 2.))), 0., .1);
            }
        }

        beginTest("Linear phase: 7 ms at 100 Hz, full-range channels only delayed, no dip in the sum");
        {
            BassFilter f;
            make(f, Model::linearPhase, false);
            const auto h = impulseResponse(f);
            for (int ch = 0; ch < Channels; ++ch) {
                expectEquals(h.getSample(ch, 336), 1.f);
                expectWithinAbsoluteError(h.getMagnitude(ch, 0, 336), 0.f, 1e-9f);
                expectWithinAbsoluteError(h.getMagnitude(ch, 337, 4000), 0.f, 1e-9f);
            }
            for (int n = 0; n <= 336; ++n) {
                expectWithinAbsoluteError(h.getSample(Channels, 336 - n), h.getSample(Channels, 336 + n), 1e-7f);
            }
            auto lowest = 100.;
            for (auto freq = 10.; freq < 2000.; freq += 7.) {
                lowest = juce::jmin(lowest, toDb(std::abs(response(h, 0, freq) + response(h, Channels, freq))));
            }
            expect(lowest > -.1, "lowest " + juce::String{lowest});
        }

        beginTest("With the highpass, sub and mains add up flat, for every model");
        for (const auto model: {Model::linearPhase, Model::linkwitzRiley4, Model::linkwitzRiley2}) {
            BassFilter f;
            make(f, model, true);
            const auto h = impulseResponse(f);
            for (const auto freq: frequencies) {
                expectWithinAbsoluteError(toDb(std::abs(response(h, 0, freq) + response(h, Channels, freq))), 0., .1);
            }
            // Every channel alike.
            for (int ch = 1; ch < Channels; ++ch) {
                expectWithinAbsoluteError(std::abs(response(h, ch, 70.) - response(h, 0, 70.)), 0., 1e-6);
            }
        }

        beginTest("Linkwitz-Riley without highpass leaves the Ambisonic channels alone");
        for (const auto model: {Model::linkwitzRiley4, Model::linkwitzRiley2}) {
            BassFilter f;
            make(f, model, false);
            const auto h = impulseResponse(f);
            expectEquals(h.getSample(7, 0), 1.f);
            expectEquals(h.getMagnitude(7, 1, 4000), 0.f);
        }

        beginTest("Inactive: the Ambisonic channels unchanged, the sub feed silent");
        {
            BassFilter f;
            f.prepare(Fs, Block, Channels);
            auto b = impulseResponse(f, 512);
            expectEquals(b.getSample(3, 0), 1.f);
            expectEquals(b.getMagnitude(3, 1, 511), 0.f);
            expectEquals(b.getMagnitude(Channels, 0, 512), 0.f);
        }

        beginTest("The same result for any block size, also larger than prepared");
        for (const auto model: {Model::linearPhase, Model::linkwitzRiley4}) {
            BassFilter a, b, c;
            make(a, model, true);
            make(b, model, true);
            make(c, model, true);
            const auto x = impulseResponse(a, 4096, 256), y = impulseResponse(b, 4096, 33), z = impulseResponse(c, 4096, 1000);
            auto difference = 0.f;
            for (int n = 0; n < 4096; ++n) {
                for (const auto ch: {0, 24, Channels}) {
                    difference = juce::jmax(difference, std::abs(x.getSample(ch, n) - y.getSample(ch, n)),
                                            std::abs(x.getSample(ch, n) - z.getSample(ch, n)));
                }
            }
            expect(difference < 1e-5f, juce::String{difference});
        }

        beginTest("Changing the model fades: no clicks, and back to full level");
        {
            BassFilter f;
            make(f, Model::linkwitzRiley4, false);
            juce::AudioBuffer<float> b(Channels + 1, Block);
            auto previous = 0.f, largestStep = 0.f, level = 0.f;
            auto n = 0;
            auto hasBeenSilent = false;
            for (int block = 0; block < 200; ++block) {
                if (block == 50) f.setSettings({true, Model::linearPhase, 100.f, false});
                if (block == 120) f.setSettings({true, Model::linkwitzRiley2, 60.f, true});
                for (int i = 0; i < Block; ++i, ++n) {
                    const auto x = static_cast<float>(std::sin(2. * juce::MathConstants<double>::pi * 300. * n / Fs));
                    for (int ch = 0; ch < Channels; ++ch) b.setSample(ch, i, x);
                }
                f.process(b);
                for (int i = 0; i < Block; ++i) {
                    largestStep = juce::jmax(largestStep, std::abs(b.getSample(5, i) - previous));
                    previous = b.getSample(5, i);
                }
                if (block > 50 && b.getMagnitude(5, 0, Block) < 1e-6f) hasBeenSilent = true;
                level = b.getMagnitude(5, 0, Block);
            }
            // A 300 Hz sine moves by at most 0.0393 per sample.
            expect(largestStep < .045f, juce::String{largestStep});
            expect(hasBeenSilent);
            expectWithinAbsoluteError(level, 1.f, .06f);
        }

        beginTest("The stream delay");
        {
            StreamDelay d;
            d.setDelaySeconds(.007);
            d.prepare(Fs, 2);
            juce::AudioBuffer<float> b(2, 1000);
            b.clear();
            b.setSample(1, 0, 1.f);
            d.process(b);
            expectEquals(b.getSample(1, 336), 1.f);
            expectEquals(b.getMagnitude(1, 0, 336), 0.f);
        }

        //======================================================================

        const auto module = [](const juce::String &ip, const int protocol, const bool connected = true)
        {
            ananas::ModuleInfo info;
            info.numSpeakers = 4;
            info.firmwareType = ananas::Utils::FirmwareType::ambisonicsModule;
            info.speakerProtocol = protocol;
            return ananas::ModuleList::Entry{ip, info, connected};
        };
        const auto speaker = [](const juce::String &ip, const int output, const SpeakerRole role)
        {
            Speaker s;
            s.position = {static_cast<float>(output), 0.f};
            s.moduleIp = ip;
            s.output = output;
            s.role = role;
            return s;
        };
        SpeakerLayout layout;
        layout.setSpeakers({speaker("a", 0, SpeakerRole::fullRange), speaker("a", 1, SpeakerRole::subwoofer),
                            speaker("b", 0, SpeakerRole::fullRange)});
        BassManagement bass;
        bass.filterModel = Model::linearPhase;

        beginTest("The server filters for connected subs on protocol 3");
        {
            const auto r = RenderLayout::compute(layout, {module("a", 3), module("b", 3)}, bass);
            expect(r.bassFilter == BassFilterSettings{true, Model::linearPhase, 100.f, true});
            // The modules don't filter.
            expectEquals(r.moduleOutputs.at("a")[1].crossoverHz, 0.f);
            expectEquals(r.moduleOutputs.at("b")[0].crossoverHz, 0.f);
            expect(r.moduleOutputs.at("a")[1].role == SpeakerRole::subwoofer);

            expect(!RenderLayout::compute(layout, {module("a", 2), module("b", 3)}, bass).bassFilter.isActive);
            expect(!RenderLayout::compute(layout, {module("a", 3, false), module("b", 3)}, bass).bassFilter.isActive);
            expect(RenderLayout::compute(layout, {module("a", 2), module("b", 3)}, bass).bassFilter == BassFilterSettings{});
        }

        beginTest("No highpass on the server while an older Ambisonics module is connected");
        {
            const auto mixed = RenderLayout::compute(layout, {module("a", 3), module("b", 2)}, bass);
            expect(mixed.bassFilter.isActive && !mixed.bassFilter.highpass);
            // Protocol 2 modules filter themselves, as before.
            expectEquals(mixed.moduleOutputs.at("b")[0].crossoverHz, 100.f);
            expect(RenderLayout::compute(layout, {module("a", 3), module("b", 2, false)}, bass).bassFilter.highpass);

            const auto hasWarning = [&](const std::vector<ananas::ModuleList::Entry> &modules)
            {
                const auto problems = checkLayout(layout, modules);
                return std::any_of(problems.begin(), problems.end(), [](const LayoutProblem &p)
                {
                    return p.type == LayoutProblem::Type::mixedSubwooferProtocols;
                });
            };
            expect(hasWarning({module("a", 3), module("b", 2)}));
            expect(!hasWarning({module("a", 3), module("b", 3)}));
            expect(!hasWarning({module("a", 2), module("b", 2)}));
        }

        beginTest("The filter model is saved; unknown models are Linkwitz-Riley 4");
        {
            BassManagementSetup a, b;
            a.set(bass);
            b.fromValueTree(a.toValueTree());
            expect(b.get() == bass);
            expect(bassFilterModelFromString("?") == Model::linkwitzRiley4);
        }

        // Not a check: the load of the most expensive settings.
        for (const auto crossover: {100.f, 40.f}) {
            BassFilter f;
            make(f, Model::linearPhase, true, crossover);
            juce::AudioBuffer<float> b(Channels + 1, Block);
            b.clear();
            const auto start = std::chrono::steady_clock::now();
            for (int i = 0; i < 100; ++i) f.process(b);
            const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
            logMessage("Linear phase with highpass at " + juce::String{crossover} + " Hz: "
                       + juce::String{100. * elapsed.count() / (100. * Block / Fs), 1} + " % of real time");
        }
    }
};

static BassFilterTests bassFilterTests;
