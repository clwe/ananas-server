#ifndef LOCALINTERFACE_H
#define LOCALINTERFACE_H

#include <juce_core/juce_core.h>
#include <vector>

namespace ananas::Server
{
    // A network interface that has the server's address.
    struct LocalInterface
    {
        juce::String name;
        // Changes if the system creates the interface anew.
        unsigned int index{0};
        juce::String subnetMask;
    };

    inline bool operator==(const LocalInterface &a, const LocalInterface &b)
    {
        return a.name == b.name && a.index == b.index && a.subnetMask == b.subnetMask;
    }

    // Usually one; none if e.g. the Ethernet adapter isn't connected.
    std::vector<LocalInterface> findLocalInterfaces(const juce::String &ip);

    // An Ethernet adapter that's connected. The system only gives it its address
    // while it has a link.
    struct EthernetAdapter
    {
        // As in the system settings, with the device, e.g. "AX88179A (en13)".
        juce::String name;
        bool hasLink{false};
        // Set up (manually) with the address.
        bool hasAddress{false};
    };

    // Only on macOS; empty elsewhere.
    std::vector<EthernetAdapter> findEthernetAdapters(const juce::String &ip);

    // Whether a subnet mask covers another one, e.g. 255.0.0.0 covers
    // 255.255.0.0.
    bool coversSubnet(const juce::String &mask, const juce::String &other);

    // What's wrong with the network settings, and what the user can do about
    // it; empty if nothing is.
    juce::String describeInterfaceProblem(const std::vector<LocalInterface> &found, const std::vector<EthernetAdapter> &adapters,
                                          const juce::String &ip, const juce::String &subnetMask);

    /**
     * Joins a multicast group on the interface with this address, and sends
     * multicasts there. Does nothing if the socket is in the group.
     * @param renew Leave it first: the membership may belong to an interface
     * that's gone.
     * @return Whether the socket is in the group now.
     */
    bool joinMulticastGroup(int socketHandle, const juce::String &group, const juce::String &interfaceIP, bool renew);

    /**
     * When sockets have to join their multicast groups again: the system
     * forgets the memberships when the interface goes away, e.g. because the
     * USB Ethernet adapter is unplugged.
     */
    class LocalInterfaceWatcher
    {
    public:
        enum class Action
        {
            nothing,
            // Join, if need be, e.g. because that failed before.
            join,
            // Leave and join.
            renew,
        };

        static constexpr juce::uint32 CheckIntervalMs{5000};

        Action update(const std::vector<LocalInterface> &found, juce::uint32 nowMs);

    private:
        std::vector<LocalInterface> interfaces;
        bool wasUpdated{false};
        juce::uint32 lastActionTimeMs{0};
    };
}

#endif //LOCALINTERFACE_H
