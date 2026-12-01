#include "ReceiveFrom.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <cerrno>

namespace ananas::Server
{
    int receiveFrom(const int socketHandle, void *buffer, const int bufferSize, juce::String &senderIP)
    {
        sockaddr_in sender{};
        socklen_t senderSize{sizeof(sender)};
        const auto size{
            ::recvfrom(socketHandle, buffer, static_cast<size_t>(bufferSize), MSG_DONTWAIT,
                       reinterpret_cast<sockaddr *>(&sender), &senderSize)
        };

        if (size < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? 0 : -1;

        char ip[INET_ADDRSTRLEN]{};
        if (::inet_ntop(AF_INET, &sender.sin_addr, ip, sizeof(ip)) == nullptr) return -1;

        senderIP = juce::String{ip};
        return static_cast<int>(size);
    }
}
