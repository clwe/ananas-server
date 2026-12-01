#include <LocalInterface.h>
#include <ErrorReporter.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

class LocalInterfaceTests final : public juce::UnitTest
{
public:
    LocalInterfaceTests() : UnitTest("LocalInterface", "Server") {}

    void runTest() override
    {
        using namespace ananas::Server;
        using Action = LocalInterfaceWatcher::Action;
        const LocalInterface adapter{"en13", 13, "255.255.0.0"}, recreated{"en13", 21, "255.255.0.0"}, loopback{"lo0", 1, "255.255.0.0"};

        beginTest("Sockets join again when the interface comes back");
        {
            LocalInterfaceWatcher w;
            expect(w.update({adapter}, 1000) == Action::join);
            expect(w.update({adapter}, 1500) == Action::nothing);
            expect(w.update({adapter}, 5999) == Action::nothing);
            // Now and then, in case it failed.
            expect(w.update({adapter}, 6000) == Action::join);
            expect(w.update({adapter}, 6500) == Action::nothing);

            expect(w.update({}, 7000) == Action::nothing);
            expect(w.update({}, 60000) == Action::nothing);
            expect(w.update({adapter}, 60500) == Action::renew);
            expect(w.update({adapter}, 61000) == Action::nothing);

            // Gone and back between two looks.
            expect(w.update({recreated}, 61500) == Action::renew);
            expect(w.update({recreated}, 62000) == Action::nothing);
        }

        beginTest("Not there at the start");
        {
            LocalInterfaceWatcher w;
            expect(w.update({}, 0) == Action::nothing);
            expect(w.update({adapter}, 500) == Action::renew);
        }

        beginTest("The same address on two interfaces");
        {
            LocalInterfaceWatcher w;
            w.update({adapter, loopback}, 0);
            expect(w.update({adapter}, 500) == Action::renew);
        }

        beginTest("What the user can do about it");
        {
            const juce::String ip{"192.168.10.10"}, mask{"255.255.0.0"};
            const auto describe = [&](const std::vector<LocalInterface> &found, const std::vector<EthernetAdapter> &adapters = {})
            {
                return describeInterfaceProblem(found, adapters, ip, mask);
            };

            expect(describe({adapter}).isEmpty());
            expect(describe({adapter, loopback}).contains("en13, lo0"));

            // The modules' addresses differ in the third number.
            for (const auto *wrong: {"255.255.255.0", "255.255.255.255", "255.255.128.0", ""}) {
                const auto text = describe({{"en13", 13, wrong}});
                expect(text.startsWith("Speaker positions") && text.contains("en13") && text.endsWith("to 255.255.0.0"), wrong);
            }
            expect(describe({{"en13", 13, "255.0.0.0"}}).isEmpty());

#if JUCE_MAC
            expect(describe({}).startsWith("No Ethernet link. Please connect"));

            // The link is there, the settings aren't.
            const auto wrongSettings = describe({}, {{"AX (en13)", true, false}});
            expect(wrongSettings.startsWith("Please set AX (en13) to IP address 192.168.10.10, subnet mask 255.255.0.0"));
            // Another one is set up, but isn't in use: set up this one.
            expect(describe({}, {{"AX (en13)", true, false}, {"Dell (en12)", false, true}}).startsWith("Please set AX (en13) to"));
            expect(describe({}, {{"AX", true, false}, {"Dell", true, false}}).startsWith("Please set AX or Dell to"));

            // Settled in a moment.
            expect(describe({}, {{"AX", true, true}, {"Dell", false, true}}).startsWith("Waiting"));

            // No cable: the settings only if they're wrong as well.
            const auto noCable = describe({}, {{"AX", false, true}, {"Dell", false, false}});
            expect(noCable.startsWith("No Ethernet link: AX has none") && !noCable.contains("Dell") && !noCable.contains("subnet"));
            expect(describe({}, {{"AX", false, true}, {"Dell", false, true}}).contains("AX and Dell have none"));
            const auto neither = describe({}, {{"AX", false, false}});
            expect(neither.startsWith("No Ethernet link. Please connect") && neither.contains("subnet mask 255.255.0.0"));
#endif
        }

        beginTest("Subnet masks");
        {
            expect(coversSubnet("255.255.0.0", "255.255.0.0"));
            expect(coversSubnet("255.254.0.0", "255.255.0.0"));
            expect(!coversSubnet("255.255.255.0", "255.255.0.0"));
            expect(!coversSubnet("", "255.255.0.0"));
            expect(!coversSubnet("nonsense", "255.255.0.0"));
            const auto loopbacks = findLocalInterfaces("127.0.0.1");
            expect(loopbacks.size() == 1 && loopbacks[0].subnetMask == "255.0.0.0");
        }

        beginTest("Ethernet adapters");
        {
            for (const auto &a: findEthernetAdapters("203.0.113.7")) expect(a.name.isNotEmpty() && !a.hasAddress);
        }

        beginTest("An error is reported once");
        {
            ananas::ErrorReporter errors;
            expect(errors.report("(test) a"));
            expect(!errors.report("(test) a"));
            expect(errors.report("(test) b"));
            expect(errors.report("(test) a"));
            errors.clear();
            expect(errors.report("(test) a"));
        }

        beginTest("The clock's overflow");
        {
            LocalInterfaceWatcher w;
            w.update({adapter}, 0xfffffff0u);
            expect(w.update({adapter}, 100) == Action::nothing);
            expect(w.update({adapter}, 6000) == Action::join);
        }

        beginTest("Finding the interface");
        {
            const auto found = findLocalInterfaces("127.0.0.1");
            expectEquals(static_cast<int>(found.size()), 1);
            expect(!found.empty() && found[0].index > 0 && found[0].name.startsWith("lo"));
            expect(findLocalInterfaces("203.0.113.7").empty());
            expect(findLocalInterfaces("nonsense").empty());
            expect(findLocalInterfaces("").empty());
        }

        beginTest("Joining: once, again, and after losing the membership");
        {
            const juce::String group{"239.255.77.77"}, ip{"127.0.0.1"};
            const auto fd = ::socket(AF_INET, SOCK_DGRAM, 0);
            const auto drop = [&]
            {
                ip_mreq request{};
                ::inet_pton(AF_INET, group.toRawUTF8(), &request.imr_multiaddr);
                ::inet_pton(AF_INET, ip.toRawUTF8(), &request.imr_interface);
                return ::setsockopt(fd, IPPROTO_IP, IP_DROP_MEMBERSHIP, &request, sizeof(request)) == 0;
            };

            expect(joinMulticastGroup(fd, group, ip, false));
            expect(joinMulticastGroup(fd, group, ip, false));
            expect(joinMulticastGroup(fd, group, ip, true));
            expect(drop());
            expect(!drop()); // was in the group once only
            expect(joinMulticastGroup(fd, group, ip, true));
            expect(drop());
            expect(joinMulticastGroup(fd, group, ip, false));
            expect(drop());

            expect(!joinMulticastGroup(fd, group, "203.0.113.7", true));
            expect(!joinMulticastGroup(fd, "nonsense", ip, false));
            expect(!joinMulticastGroup(-1, group, ip, false));
            ::close(fd);
        }
    }
};

static LocalInterfaceTests localInterfaceTests;
