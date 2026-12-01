#include <ReceiveFrom.h>
#include <juce_core/juce_core.h>
#include <arpa/inet.h>
#include <atomic>
#include <thread>

class ReceiveFromTests final : public juce::UnitTest
{
public:
    ReceiveFromTests() : UnitTest("ReceiveFrom", "Server") {}

    void runTest() override
    {
        using ananas::Server::receiveFrom;
        const juce::String localhost{"127.0.0.1"};

        juce::DatagramSocket receiver, sender;
        if (!receiver.bindToPort(0, localhost) || !sender.bindToPort(0, localhost)) {
            beginTest("Needs the loopback interface");
            expect(false);
            return;
        }
        const auto handle{receiver.getRawSocketHandle()};
        const auto port{receiver.getBoundPort()};
        char buffer[16]{};

        beginTest("Doesn't wait, and keeps the address if there's nothing");
        {
            juce::String ip{"before"};
            const auto start{juce::Time::getMillisecondCounterHiRes()};
            expectEquals(receiveFrom(handle, buffer, sizeof(buffer), ip), 0);
            expect(juce::Time::getMillisecondCounterHiRes() - start < 100.);
            expectEquals(ip, juce::String{"before"});
        }

        beginTest("One datagram at a time, with the sender's address");
        {
            sender.write(localhost, port, "one", 3);
            sender.write(localhost, port, "three", 5);
            // Longer than the buffer: cut off, and the rest is dropped.
            sender.write(localhost, port, "01234567890123456789", 20);

            for (const auto expected: {3, 5, 16}) {
                juce::String ip;
                expect(receiver.waitUntilReady(true, 1000) == 1);
                expectEquals(receiveFrom(handle, buffer, sizeof(buffer), ip), expected);
                expectEquals(ip, localhost);
            }
            juce::String ip;
            expectEquals(receiveFrom(handle, buffer, sizeof(buffer), ip), 0);
        }

        beginTest("Errors");
        {
            juce::String ip;
            expectEquals(receiveFrom(-1, buffer, sizeof(buffer), ip), -1);
        }

        beginTest("Another thread converting addresses doesn't interfere");
        {
            // Overwrites inet_ntoa()'s buffer all the time.
            std::atomic<bool> done{false};
            std::thread other{[&done]
            {
                in_addr address{};
                ::inet_aton("192.168.198.18", &address);
                while (!done) juce::ignoreUnused(::inet_ntoa(address));
            }};

            auto numWrong = 0;
            for (int i = 0; i < 20000; ++i) {
                sender.write(localhost, port, "x", 1);
                juce::String ip;
                if (receiver.waitUntilReady(true, 1000) != 1
                    || receiveFrom(handle, buffer, sizeof(buffer), ip) != 1 || ip != localhost) ++numWrong;
            }
            done = true;
            other.join();
            expectEquals(numWrong, 0);
        }
    }
};

static ReceiveFromTests receiveFromTests;
