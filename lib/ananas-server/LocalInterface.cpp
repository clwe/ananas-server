#include "LocalInterface.h"
#include <arpa/inet.h>
#include <cerrno>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#if JUCE_MAC
#include <SystemConfiguration/SystemConfiguration.h>
#endif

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

#if JUCE_MAC
    namespace
    {
        // Releases a Core Foundation object.
        template<typename T>
        struct Owned
        {
            explicit Owned(T o) : object(o) {}
            ~Owned() { if (object != nullptr) CFRelease(object); }
            T object;
            JUCE_DECLARE_NON_COPYABLE(Owned)
        };

        // The value of a dictionary, if it's of this type.
        template<typename T>
        T getValue(CFDictionaryRef dictionary, CFStringRef key, const CFTypeID type)
        {
            const auto value{CFDictionaryGetValue(dictionary, key)};
            return value != nullptr && CFGetTypeID(value) == type ? static_cast<T>(value) : nullptr;
        }
    }

    std::vector<ConfiguredAdapter> findConfiguredAdapters(const juce::String &ip)
    {
        std::vector<ConfiguredAdapter> adapters;

        const Owned store{SCDynamicStoreCreate(nullptr, CFSTR("Ananas"), nullptr, nullptr)};
        if (store.object == nullptr) return adapters;

        const Owned keys{SCDynamicStoreCopyKeyList(store.object, CFSTR("Setup:/Network/Service/[^/]+/IPv4"))};
        if (keys.object == nullptr) return adapters;

        for (CFIndex i{0}; i < CFArrayGetCount(keys.object); ++i) {
            const auto key{static_cast<CFStringRef>(CFArrayGetValueAtIndex(keys.object, i))};
            const Owned ipv4{SCDynamicStoreCopyValue(store.object, key)};
            if (ipv4.object == nullptr || CFGetTypeID(ipv4.object) != CFDictionaryGetTypeID()) continue;

            const auto addresses{
                getValue<CFArrayRef>(static_cast<CFDictionaryRef>(ipv4.object), CFSTR("Addresses"), CFArrayGetTypeID())
            };
            const Owned wanted{ip.toCFString()};
            if (addresses == nullptr
                || !CFArrayContainsValue(addresses, CFRangeMake(0, CFArrayGetCount(addresses)), wanted.object)) continue;

            // Which device the service uses, next to its address.
            const Owned interfaceKey{juce::String::fromCFString(key).replace("/IPv4", "/Interface").toCFString()};
            const Owned device{SCDynamicStoreCopyValue(store.object, interfaceKey.object)};
            if (device.object == nullptr || CFGetTypeID(device.object) != CFDictionaryGetTypeID()) continue;
            const auto name{
                getValue<CFStringRef>(static_cast<CFDictionaryRef>(device.object), CFSTR("DeviceName"), CFStringGetTypeID())
            };
            if (name == nullptr) continue;

            // Only for adapters that are connected.
            const auto deviceName{juce::String::fromCFString(name)};
            const Owned linkKey{("State:/Network/Interface/" + deviceName + "/Link").toCFString()};
            const Owned link{SCDynamicStoreCopyValue(store.object, linkKey.object)};
            if (link.object == nullptr || CFGetTypeID(link.object) != CFDictionaryGetTypeID()) continue;
            const auto isActive{
                getValue<CFBooleanRef>(static_cast<CFDictionaryRef>(link.object), CFSTR("Active"), CFBooleanGetTypeID())
            };
            const auto title{
                getValue<CFStringRef>(static_cast<CFDictionaryRef>(device.object), CFSTR("UserDefinedName"), CFStringGetTypeID())
            };
            adapters.push_back({title != nullptr ? juce::String::fromCFString(title) + " (" + deviceName + ")" : deviceName,
                                isActive != nullptr && CFBooleanGetValue(isActive)});
        }

        return adapters;
    }
#else
    std::vector<ConfiguredAdapter> findConfiguredAdapters(const juce::String &)
    {
        return {};
    }
#endif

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

    juce::String LocalInterfaceWatcher::getProblem(const juce::String &ip, const std::vector<ConfiguredAdapter> &adapters) const
    {
        if (!wasUpdated) return {};
        if (interfaces.empty()) {
            if (adapters.empty()) {
                return "No network interface with the address " + ip + ": is the Ethernet adapter connected?";
            }

            // It's about to get its address, or is set up differently now.
            // Others, without a link, aren't the problem then.
            const auto hasLink{std::any_of(adapters.begin(), adapters.end(), [](const auto &a) { return a.hasLink; })};
            if (hasLink) return "Waiting for the network interface to get the address " + ip;

            // Which of them is meant isn't known; it may also be one that
            // isn't connected.
            juce::StringArray names;
            for (const auto &a: adapters) names.add(a.name);
            return "No Ethernet link: " + names.joinIntoString(" and ") + (names.size() == 1 ? " has" : " have")
                   + " none. Check the cable, the switch, and that the right adapter is connected";
        }
        if (interfaces.size() == 1) return {};

        juce::StringArray names;
        for (const auto &i: interfaces) names.add(i.name);
        return "Several network interfaces have the address " + ip + ": " + names.joinIntoString(", ");
    }
}
