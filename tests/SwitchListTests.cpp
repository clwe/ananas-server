#include <SwitchInfo.h>
#include <AnanasUtils.h>

class SwitchListTests final : public juce::UnitTest
{
public:
    SwitchListTests() : UnitTest("SwitchList", "Server") {}

    void runTest() override
    {
        ananas::SwitchList list;

        list.setSwitch("switch_1", "192.168.10.2", "admin", "secret");
        list.setSwitch("switch_2", "192.168.10.3", "admin", "other");

        const auto saved{list.toValueTree()};
        ananas::SwitchList restored;
        restored.fromValueTree(saved);

        beginTest("Save and restore");
        {
            expectEquals(saved.getNumChildren(), 2);
            expectEquals(saved.getChild(0).getProperty(ananas::Utils::Identifiers::SwitchIpPropertyID).toString(),
             juce::String{"192.168.10.2"});
            expect(restored.toValueTree().isEquivalentTo(saved));
        }

        auto withForeignChild{saved.createCopy()};
        juce::ValueTree foreign{"NotASwitch"};
        foreign.setProperty(ananas::Utils::Identifiers::SwitchIdentifierPropertyID, "switch_3", nullptr);
        withForeignChild.addChild(foreign, -1, nullptr);

        ananas::SwitchList filtered;
        filtered.fromValueTree(withForeignChild);

        beginTest("Filter foreign nodes");
        {
            expect(filtered.toValueTree().isEquivalentTo(saved));   // switch_3 must not appear
        }

        auto *answer{new juce::DynamicObject()};
        answer->setProperty(ananas::Utils::Identifiers::SwitchFreqDriftPropertyId, 12);
        answer->setProperty(ananas::Utils::Identifiers::SwitchOffsetPropertyId, -5);
        juce::Array<juce::var> response; response.add(answer);
        list.handleResponse("switch_1", response);

        beginTest("Check switch status fields");
        {
            // With status: the child for switch_1 has drift and offset.
            const auto withStatus{list.toValueTree(true)};
            const auto switch1{withStatus.getChildWithProperty(ananas::Utils::Identifiers::SwitchIdentifierPropertyID, "switch_1")};

            expect(switch1.isValid());
            expectEquals(static_cast<int>(switch1.getProperty(ananas::Utils::Identifiers::SwitchFreqDriftPropertyId)), 12);
            expectEquals(static_cast<int>(switch1.getProperty(ananas::Utils::Identifiers::SwitchOffsetPropertyId)), -5);

            // Without status (what gets saved): no drift or offset.
            const auto withoutStatus{list.toValueTree()};
            const auto savedSwitch1{withoutStatus.getChildWithProperty(ananas::Utils::Identifiers::SwitchIdentifierPropertyID, "switch_1")};

            expect(!savedSwitch1.hasProperty(ananas::Utils::Identifiers::SwitchFreqDriftPropertyId));
            expect(!savedSwitch1.hasProperty(ananas::Utils::Identifiers::SwitchOffsetPropertyId));
        }

        beginTest("PTP status");
        {
            using Status = ananas::SwitchPtpStatus;
            const auto parse{[](const char *json) { return Status::fromResponse(juce::JSON::parse(json)); }};

            // Values are strings in the switch's JSON.
            const auto following{parse(R"([{"freq-drift":"-1234","gm-clock-id":"ab:cd","i-am-gm":"false","offset":"-17"}])")};
            expect(following.isOk);
            expectEquals(following.text, juce::String{"Following ab:cd"});
            expect(following.freqDrift == juce::int64{-1234} && following.offset == juce::int64{-17});

            const auto grandmaster{parse(R"([{"freq-drift":"0","gm-clock-id":"ab:cd","i-am-gm":"true","offset":"0"}])")};
            expect(!grandmaster.isOk && grandmaster.text.contains("grandmaster"));
            expect(!grandmaster.freqDrift && !grandmaster.offset);
            expect(parse(R"([{"i-am-gm":true,"offset":"0","freq-drift":"0"}])").text == grandmaster.text);

            const auto notRunning{parse(R"([{".about":"ports are not running","name":"ptp1"}])")};
            expect(!notRunning.isOk && !notRunning.offset);
            expectEquals(notRunning.text, juce::String{"PTP: ports are not running"});

            // Random times, beyond 32 bits.
            const auto garbage{parse(R"([{"freq-drift":"5","gm-clock-id":"ab","i-am-gm":"false","offset":"281474976709160875000"}])")};
            expect(!garbage.isOk);
            const auto big{parse(R"([{"freq-drift":"5","gm-clock-id":"ab","i-am-gm":"false","offset":"-9000000000000"}])")};
            expect(!big.isOk && big.text.endsWith("not settled") && big.offset == juce::int64{-9000000000000});
            expect(!parse(R"([{"freq-drift":"100001","i-am-gm":"false","offset":"0"}])").isOk);
            expect(parse(R"([{"freq-drift":"-100000","i-am-gm":"false","offset":"100000"}])").isOk);

            expect(!parse(R"([{"i-am-gm":"false","name":"ptp1"}])").isOk);
            expectEquals(parse("[]").text, juce::String{"Waiting for PTP"});
            expectEquals(Status::fromResponse({}).text, juce::String{"No response"});
            expectEquals(parse(R"({"error":401,"message":"Unauthorized"})").text, juce::String{"Error: Unauthorized"});
            expectEquals(parse(R"({"error":400,"message":"Bad Request","detail":"no such item"})").text, juce::String{"Error: no such item"});
            expect(!parse(R"("text")").isOk);
            expect(!parse(R"([1])").isOk);
            expect(!parse(R"([null])").isOk);
        }

        beginTest("Old values don't stay when the switch stops following");
        {
            using Ids = ananas::Utils::Identifiers;
            const auto get{
                [&list](const juce::Identifier &property)
                {
                    return list.toValueTree(true).getChildWithProperty(Ids::SwitchIdentifierPropertyID, "switch_1")[property].toString();
                }
            };
            expectEquals(get(Ids::SwitchOffsetPropertyId), juce::String{"-5"});
            for (const auto *json: {R"([{"i-am-gm":"true","freq-drift":"0","offset":"0"}])", "[]", R"({"error":401})"}) {
                list.handleResponse("switch_1", response);
                expectEquals(get(Ids::SwitchOffsetPropertyId), juce::String{"-5"});
                list.handleResponse("switch_1", juce::JSON::parse(json));
                expectEquals(get(Ids::SwitchOffsetPropertyId), juce::String{});
                expectEquals(get(Ids::SwitchFreqDriftPropertyId), juce::String{});
            }
            list.handleResponse("switch_1", response);
            list.handleResponse("switch_1", {});
            expectEquals(get(Ids::SwitchStatusPropertyId), juce::String{"No response"});
            expectEquals(get(Ids::SwitchOffsetPropertyId), juce::String{});
            // Nothing of it is saved.
            expect(!list.toValueTree().getChild(0).hasProperty(Ids::SwitchStatusPropertyId));
        }

        beginTest("Entries for the switch inspector");
        {
            const auto entries{list.getEntries()};
            expectEquals(static_cast<int>(entries.size()), 2);
            expectEquals(entries[0].id.toString(), juce::String{"switch_1"});
            expectEquals(entries[0].ip, juce::String{"192.168.10.2"});
            expectEquals(entries[0].username, juce::String{"admin"});
            expectEquals(entries[0].password, juce::String{"secret"});
        }

        beginTest("PTP reset request is taken once");
        {
            expect(!list.takePtpResetRequest("switch_1"));
            list.requestPtpReset("switch_1");
            expect(!list.takePtpResetRequest("switch_2"));
            expect(list.takePtpResetRequest("switch_1"));
            expect(!list.takePtpResetRequest("switch_1"));
            // Unknown switches are ignored.
            list.requestPtpReset("switch_9");
            expect(!list.takePtpResetRequest("switch_9"));
        }

        beginTest("Remove a switch");
        {
            list.removeSwitch("switch_2");
            const auto tree{list.toValueTree()};
            expectEquals(tree.getNumChildren(), 1);
            expect(tree.getChildWithProperty(ananas::Utils::Identifiers::SwitchIdentifierPropertyID, "switch_1").isValid());
            expect(!tree.getChildWithProperty(ananas::Utils::Identifiers::SwitchIdentifierPropertyID, "switch_2").isValid());
        }
    }
};

static SwitchListTests switchListTests;
