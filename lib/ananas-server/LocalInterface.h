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
    };

    inline bool operator==(const LocalInterface &a, const LocalInterface &b)
    {
        return a.name == b.name && a.index == b.index;
    }

    // Usually one; none if e.g. the Ethernet adapter isn't connected.
    std::vector<LocalInterface> findLocalInterfaces(const juce::String &ip);

    // A network adapter that's connected and set up with an address. The system
    // only gives it the address while it has a link.
    struct ConfiguredAdapter
    {
        // As in the system settings, with the device, e.g. "AX88179A (en13)".
        juce::String name;
        bool hasLink{false};
    };

    // Only on macOS; empty elsewhere.
    std::vector<ConfiguredAdapter> findConfiguredAdapters(const juce::String &ip);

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

        // For the user; empty if there's none.
        [[nodiscard]] juce::String getProblem(const juce::String &ip, const std::vector<ConfiguredAdapter> &adapters) const;

    private:
        std::vector<LocalInterface> interfaces;
        bool wasUpdated{false};
        juce::uint32 lastActionTimeMs{0};
    };
}

#endif //LOCALINTERFACE_H
