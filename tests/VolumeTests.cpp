#include <Volume.h>
#include <CustomLayout.h>
#include <LayoutFile.h>
#include <cmath>

using namespace ananas::WFS;

class VolumeTests final : public juce::UnitTest
{
public:
    VolumeTests() : UnitTest("Volume", "Renderer") {}

    void runTest() override
    {
        beginTest("Register values, as the firmware rounds them");
        {
            expectEquals(Volume::toRegister(0.f), 0);
            expectEquals(Volume::toRegister(6.f), 0);
            expectEquals(Volume::toRegister(-.1f), 0);
            expectEquals(Volume::toRegister(-.2f), 1);
            expectEquals(Volume::toRegister(-20.f), 53);
            expectEquals(Volume::toRegister(-95.25f), 254);
            expectEquals(Volume::toRegister(-95.625f), 255);
            expectEquals(Volume::toRegister(-1000.f), 255);
            expectEquals(Volume::toRegister(NAN), 255);
            expectEquals(Volume::toRegister(-INFINITY), 255);
            for (int r = 0; r <= 255; ++r) expectEquals(Volume::toRegister(Volume::fromRegister(r)), r);
        }

        const juce::TemporaryFile temporary{".json"};
        const auto file = temporary.getFile();

        beginTest("Default, saving, and reading it back");
        {
            {
                VolumeSetup v{file};
                expectEquals(v.getVolume(), Volume::DefaultDb);
                // Nothing to save yet.
                expect(v.save());
                expect(!file.existsAsFile());
                v.setVolume(-18.1f);
                expectEquals(v.getVolume(), -18.f);
            }
            // Written when it was destroyed.
            const VolumeSetup again{file};
            expectEquals(again.getVolume(), -18.f);
        }

        beginTest("Invalid files give the default; other settings are kept");
        for (const auto *text: {"", "nonsense {", "[1]", R"({"volumeDb": "loud"})", R"({"other": 1})", R"({"volumeDb": null})"}) {
            file.replaceWithText(text);
            expectEquals(VolumeSetup{file}.getVolume(), Volume::DefaultDb, text);
        }
        {
            file.replaceWithText(R"({"volumeDb": 12.0, "other": {"a": 1}})");
            VolumeSetup v{file};
            expectEquals(v.getVolume(), 0.f);
            v.setVolume(-40.f);
            expect(v.save());
            const auto settings = juce::JSON::parse(file.loadFileAsString());
            expectEquals(static_cast<int>(settings["other"]["a"]), 1);
            expectWithinAbsoluteError(static_cast<double>(settings["volumeDb"]), -39.75, .4);
        }

        beginTest("The limit lowers the volume, and never raises it");
        {
            file.replaceWithText(R"({"volumeDb": 0})");
            VolumeSetup v{file};
            v.setLimit(-6.f);
            expectEquals(v.getVolume(), -6.f);
            v.setVolume(0.f);
            expectEquals(v.getVolume(), -6.f);
            v.setLimit(0.f);
            expectEquals(v.getVolume(), -6.f);
            // Between two steps: the quieter one.
            v.setLimit(-10.f);
            expect(v.getLimit() <= -10.f && v.getLimit() > -10.376f);
            v.setVolume(0.f);
            expect(v.getVolume() <= -10.f);
            v.setLimit(-1000.f);
            expectEquals(v.getVolume(), Volume::MutedDb);
            v.setLimit(NAN);
            expectEquals(v.getVolume(), Volume::MutedDb);
        }

        beginTest("Not a number mutes");
        {
            VolumeSetup v{file};
            v.setVolume(NAN);
            expectEquals(v.getVolume(), Volume::MutedDb);
        }

        const auto module = [](const juce::String &ip, const int reported, const int protocol = 1, const bool connected = true)
        {
            ananas::ModuleInfo info;
            info.volumeProtocol = protocol;
            info.volume = reported;
            return ananas::ModuleList::Entry{ip, info, connected};
        };

        beginTest("Sent at once, then repeated until the module reports it");
        {
            VolumeSender s;
            expect(s.getTargets({module("a", 255)}, 80, 1000) == juce::StringArray{"a"});
            expect(s.getTargets({module("a", 255)}, 80, 1100).isEmpty());
            expect(s.getTargets({module("a", 255)}, 80, 1700) == juce::StringArray{"a"});
            expect(s.getTargets({module("a", 80)}, 80, 5000).isEmpty());
            // A change goes out at once.
            expect(s.getTargets({module("a", 80)}, 90, 5010) == juce::StringArray{"a"});
            // Changed back before the module reported anything: sent, though
            // the (old) report already has that value.
            expect(s.getTargets({module("a", 80)}, 80, 5020) == juce::StringArray{"a"});
            // It restarted, and is muted.
            expect(s.getTargets({module("a", 255)}, 80, 9000) == juce::StringArray{"a"});
            // Gone and back.
            expect(s.getTargets({module("a", 255, 1, false)}, 80, 9100).isEmpty());
            expect(s.getTargets({module("a", 255)}, 80, 9200) == juce::StringArray{"a"});
        }

        beginTest("Only modules that understand it");
        {
            VolumeSender s;
            expect(s.getTargets({module("a", 0, 0), module("b", 255), module("c", 255, 1, false)}, 80, 1000)
                   == juce::StringArray{"b"});
            expectEquals(describeVolumeStatus({module("b", 80)}, 80), juce::String{});
            const auto text = describeVolumeStatus({module("a", 0, 0), module("b", 255), module("c", 255, 1, false)}, 80);
            expect(text.contains("Waiting for b") && text.contains("Not controlled: a") && !text.contains("c,"));
        }

        beginTest("The limit is part of the layout file and of the custom layout");
        {
            SpeakerLayout layout;
            layout.setMaxVolumeDb(-6.f);
            const auto read = LayoutFile::fromJson(LayoutFile::toJson(layout));
            expect(read.wasLoaded() && read.maxVolumeDb.has_value());
            expectWithinAbsoluteError(read.maxVolumeDb.value_or(99.f), -6.f, 1e-4f);

            // Without one: full level.
            const juce::String start{R"({"format": "ananas-speaker-layout", "version": 1, "speakers": [])"};
            expectEquals(LayoutFile::fromJson(start + "}").maxVolumeDb.value_or(99.f), 0.f);
            expect(!LayoutFile::toJson({}).contains("maxVolumeDb"));
            for (const auto *bad: {"\"loud\"", "1", "-200", "null"}) {
                expect(!LayoutFile::fromJson(start + ", \"maxVolumeDb\": " + bad + "}").wasLoaded(), bad);
            }

            CustomLayout custom;
            custom.setMaxVolumeDb(-12.f);
            CustomLayout restored;
            restored.fromValueTree(custom.toValueTree());
            expectEquals(restored.getLayout().getMaxVolumeDb(), -12.f);
            custom.setMaxVolumeDb(NAN);
            expectEquals(custom.getLayout().getMaxVolumeDb(), -12.f);
            custom.setMaxVolumeDb(5.f);
            expectEquals(custom.getLayout().getMaxVolumeDb(), 0.f);
        }
    }
};

static VolumeTests volumeTests;
