#include <UnusedModules.h>

class UnusedModulesTests final : public juce::UnitTest
{
public:
    UnusedModulesTests() : UnitTest("UnusedModules", "Renderer") {}

    void runTest() override
    {
        using namespace ananas::WFS;
        const auto module = [](const juce::String &ip, const bool connected) { return ananas::ModuleList::Entry{ip, {}, connected}; };

        beginTest("Neither connected nor assigned, in either layout");
        {
            LinearArraySettings linear;
            linear.slotModuleIps = {"slot", "", ""};
            SpeakerLayout custom;
            custom.setSpeakers({{{0.f, 1.f}, "speaker", 0}, {{0.f, 2.f}, {}, -1}});

            const std::vector modules{module("connected", true), module("slot", false), module("speaker", false),
                                      module("gone", false), module("phantom", false)};
            expect(findUnusedModules(modules, linear, custom) == juce::StringArray{"gone", "phantom"});
            expect(findUnusedModules({}, linear, custom).isEmpty());
            // Part of an address isn't that address.
            expect(findUnusedModules({module("speake", false)}, linear, custom) == juce::StringArray{"speake"});
        }

        beginTest("Removing from the module list");
        {
            ananas::ModuleList saved;
            saved.handlePacket("a", {});
            saved.handlePacket("b", {});
            ananas::ModuleList list;
            list.fromValueTree(saved.toValueTree()); // known, not connected
            list.handlePacket("online", {});
            list.dispatchPendingMessages();

            // Not the connected one, even if asked to.
            list.remove({"a", "online", "unknown"});
            const auto entries = list.getEntries();
            expectEquals(static_cast<int>(entries.size()), 2);
            expectEquals(entries[0].ip, juce::String{"b"});
            expectEquals(entries[1].ip, juce::String{"online"});
            expectEquals(list.toValueTree().getNumChildren(), 2);

            // Back when it announces itself.
            list.handlePacket("a", {});
            expectEquals(static_cast<int>(list.getEntries().size()), 3);
        }
    }
};

static UnusedModulesTests unusedModulesTests;
