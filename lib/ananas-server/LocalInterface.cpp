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

            char mask[INET_ADDRSTRLEN]{};
            if (i->ifa_netmask != nullptr) {
                ::inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in *>(i->ifa_netmask)->sin_addr, mask, sizeof(mask));
            }
            found.push_back({i->ifa_name, ::if_nametoindex(i->ifa_name), mask});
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

    std::vector<EthernetAdapter> findEthernetAdapters(const juce::String &ip)
    {
        std::vector<EthernetAdapter> adapters;

        const Owned store{SCDynamicStoreCreate(nullptr, CFSTR("Ananas"), nullptr, nullptr)};
        if (store.object == nullptr) return adapters;

        const Owned keys{SCDynamicStoreCopyKeyList(store.object, CFSTR("Setup:/Network/Service/[^/]+/Interface"))};
        if (keys.object == nullptr) return adapters;

        const auto copyDictionary{
            [&store](const juce::String &key) -> CFDictionaryRef
            {
                const Owned cfKey{key.toCFString()};
                const auto value{SCDynamicStoreCopyValue(store.object, cfKey.object)};
                if (value == nullptr || CFGetTypeID(value) == CFDictionaryGetTypeID()) return static_cast<CFDictionaryRef>(value);
                CFRelease(value);
                return nullptr;
            }
        };
        const auto getString{
            [](CFDictionaryRef dictionary, CFStringRef key)
            {
                const auto value{getValue<CFStringRef>(dictionary, key, CFStringGetTypeID())};
                return value != nullptr ? juce::String::fromCFString(value) : juce::String{};
            }
        };

        for (CFIndex i{0}; i < CFArrayGetCount(keys.object); ++i) {
            const auto key{juce::String::fromCFString(static_cast<CFStringRef>(CFArrayGetValueAtIndex(keys.object, i)))};
            const Owned device{copyDictionary(key)};
            // Not Wi-Fi ("AirPort"), bridges, ...
            if (device.object == nullptr || getString(device.object, CFSTR("Hardware")) != "Ethernet") continue;

            const auto deviceName{getString(device.object, CFSTR("DeviceName"))};
            if (deviceName.isEmpty()) continue;

            // Only for adapters that are connected.
            const Owned link{copyDictionary("State:/Network/Interface/" + deviceName + "/Link")};
            if (link.object == nullptr) continue;
            const auto isActive{getValue<CFBooleanRef>(link.object, CFSTR("Active"), CFBooleanGetTypeID())};

            EthernetAdapter adapter;
            const auto title{getString(device.object, CFSTR("UserDefinedName"))};
            // Some have the device in their name already.
            adapter.name = title.isEmpty() ? deviceName
                           : title.contains(deviceName) ? title
                           : title + " (" + deviceName + ")";
            adapter.hasLink = isActive != nullptr && CFBooleanGetValue(isActive);

            const Owned ipv4{copyDictionary(key.replace("/Interface", "/IPv4"))};
            if (ipv4.object != nullptr) {
                const auto addresses{getValue<CFArrayRef>(ipv4.object, CFSTR("Addresses"), CFArrayGetTypeID())};
                const Owned wanted{ip.toCFString()};
                adapter.hasAddress = addresses != nullptr
                                     && CFArrayContainsValue(addresses, CFRangeMake(0, CFArrayGetCount(addresses)), wanted.object);
            }

            // An adapter can have several sets of settings.
            const auto same{
                std::find_if(adapters.begin(), adapters.end(), [&adapter](const auto &a) { return a.name == adapter.name; })
            };
            if (same == adapters.end()) adapters.push_back(adapter);
            else same->hasAddress = same->hasAddress || adapter.hasAddress;
        }

        return adapters;
    }
#else
    std::vector<EthernetAdapter> findEthernetAdapters(const juce::String &)
    {
        return {};
    }
#endif

    bool coversSubnet(const juce::String &mask, const juce::String &other)
    {
        in_addr a{}, b{};
        return ::inet_pton(AF_INET, mask.toRawUTF8(), &a) == 1 && ::inet_pton(AF_INET, other.toRawUTF8(), &b) == 1
               && (a.s_addr & b.s_addr) == a.s_addr;
    }

    juce::String describeInterfaceProblem(const std::vector<LocalInterface> &found, const std::vector<EthernetAdapter> &adapters,
                                          const juce::String &ip, const juce::String &subnetMask)
    {
        // Short enough for the status line; where to find it as well.
        const auto settings{
            "IP address " + ip + ", subnet mask " + subnetMask
#if JUCE_MAC
            + " (System Settings > Network > Details > TCP/IP, manually)"
#endif
        };

        if (found.size() > 1) {
            juce::StringArray names;
            for (const auto &i: found) names.add(i.name);
            return "Several network interfaces have the address " + ip + ": " + names.joinIntoString(", ") + ". Keep one";
        }

        if (found.size() == 1) {
            if (coversSubnet(found[0].subnetMask, subnetMask)) return {};
            // Multicasts (audio, PTP, announcements) arrive nevertheless.
            return "Speaker positions and volume don't reach the modules: please change the subnet mask of "
                   + found[0].name + " from " + found[0].subnetMask + " to " + subnetMask;
        }

        const auto join{
            [&adapters](const auto &condition)
            {
                juce::StringArray names;
                for (const auto &a: adapters) {
                    if (condition(a)) names.add(a.name);
                }
                return names;
            }
        };

#if !JUCE_MAC
        return "No network interface has the address " + ip + ". Please set the Ethernet adapter to " + settings;
#else
        // It's about to get its address. Others aren't the problem.
        if (!join([](const auto &a) { return a.hasAddress && a.hasLink; }).isEmpty()) {
            return "Waiting for the network interface to get the address " + ip;
        }

        // The network is plugged in, but the settings are wrong.
        if (const auto names{join([](const auto &a) { return a.hasLink; })}; !names.isEmpty()) {
            return "Please set " + names.joinIntoString(" or ") + " to " + settings;
        }

        // Those that aren't set up may be any, e.g. built-in ones.
        const auto names{join([](const auto &a) { return a.hasAddress; })};
        if (names.isEmpty()) {
            return "No Ethernet link. Please connect the adapter and its cable, and set it to " + settings;
        }
        return "No Ethernet link: " + names.joinIntoString(" and ") + (names.size() == 1 ? " has" : " have")
               + " none. Please check the cable, the switch, and that the right adapter is connected";
#endif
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
}
