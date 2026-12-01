#include <LocalInterface.h>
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
        const LocalInterface adapter{"en13", 13}, recreated{"en13", 21}, loopback{"lo0", 1};

        beginTest("Sockets join again when the interface comes back");
        {
            LocalInterfaceWatcher w;
            expect(w.getProblem("a").isEmpty());
            expect(w.update({adapter}, 1000) == Action::join);
            expect(w.update({adapter}, 1500) == Action::nothing);
            expect(w.update({adapter}, 5999) == Action::nothing);
            // Now and then, in case it failed.
            expect(w.update({adapter}, 6000) == Action::join);
            expect(w.update({adapter}, 6500) == Action::nothing);
            expect(w.getProblem("a").isEmpty());

            expect(w.update({}, 7000) == Action::nothing);
            expect(w.getProblem("1.2.3.4").contains("1.2.3.4"));
            expect(w.update({}, 60000) == Action::nothing);
            expect(w.update({adapter}, 60500) == Action::renew);
            expect(w.getProblem("a").isEmpty());
            expect(w.update({adapter}, 61000) == Action::nothing);

            // Gone and back between two looks.
            expect(w.update({recreated}, 61500) == Action::renew);
            expect(w.update({recreated}, 62000) == Action::nothing);
        }

        beginTest("Not there at the start");
        {
            LocalInterfaceWatcher w;
            expect(w.update({}, 0) == Action::nothing);
            expect(w.getProblem("a").isNotEmpty());
            expect(w.update({adapter}, 500) == Action::renew);
        }

        beginTest("The same address on two interfaces");
        {
            LocalInterfaceWatcher w;
            w.update({adapter, loopback}, 0);
            expect(w.getProblem("a").contains("en13, lo0"));
            expect(w.update({adapter}, 500) == Action::renew);
            expect(w.getProblem("a").isEmpty());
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
