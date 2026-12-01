#include "LocalInterface.h"
#include <arpa/inet.h>
#include <cerrno>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>

namespace ananas::Server
{
    std::vector<LocalInterface> findLocalInterfaces(const juce::String &ip)
    {
        std::vector<LocalInterface> found;

        in_addr wanted{};
        if (::inet_pton(AF_INET, ip.toRawUTF8(), &wanted) != 1) return found;

        ifaddrs *all{nullptr};
        if (::getifaddrs(&all) != 0) return found;

        for (const auto *i{all}; i != nullptr; i = i->ifa_next) {
            if (i->ifa_addr == nullptr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_UP) == 0) continue;
            if (reinterpret_cast<const sockaddr_in *>(i->ifa_addr)->sin_addr.s_addr != wanted.s_addr) continue;
            found.push_back({i->ifa_name, ::if_nametoindex(i->ifa_name)});
        }

        ::freeifaddrs(all);
        return found;
    }

    bool joinMulticastGroup(const int socketHandle, const juce::String &group, const juce::String &interfaceIP,
                            const bool renew)
    {
        ip_mreq request{};
        if (::inet_pton(AF_INET, group.toRawUTF8(), &request.imr_multiaddr) != 1
            || ::inet_pton(AF_INET, interfaceIP.toRawUTF8(), &request.imr_interface) != 1) return false;

        // Fails if there's nothing to leave.
        if (renew) ::setsockopt(socketHandle, IPPROTO_IP, IP_DROP_MEMBERSHIP, &request, sizeof(request));

        ::setsockopt(socketHandle, IPPROTO_IP, IP_MULTICAST_IF, &request.imr_interface, sizeof(request.imr_interface));

        return ::setsockopt(socketHandle, IPPROTO_IP, IP_ADD_MEMBERSHIP, &request, sizeof(request)) == 0
               || errno == EADDRINUSE;
    }

    LocalInterfaceWatcher::Action LocalInterfaceWatcher::update(const std::vector<LocalInterface> &found,
                                                                const juce::uint32 nowMs)
    {
        const auto isFirst{!std::exchange(wasUpdated, true)};
        const auto hasChanged{found != interfaces};
        interfaces = found;

        if (found.empty()) return Action::nothing;

        // At first, sockets are about to join anyway.
        const auto action{
            hasChanged && !isFirst ? Action::renew
            : isFirst || nowMs - lastActionTimeMs >= CheckIntervalMs ? Action::join
            : Action::nothing
        };
        if (action != Action::nothing) lastActionTimeMs = nowMs;
        return action;
    }

    juce::String LocalInterfaceWatcher::getProblem(const juce::String &ip) const
    {
        if (!wasUpdated) return {};
        if (interfaces.empty()) return "No network interface with the address " + ip;
        if (interfaces.size() == 1) return {};

        juce::StringArray names;
        for (const auto &i: interfaces) names.add(i.name);
        return "Several network interfaces have the address " + ip + ": " + names.joinIntoString(", ");
    }
}
