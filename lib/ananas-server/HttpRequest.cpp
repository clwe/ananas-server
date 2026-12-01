#include "HttpRequest.h"
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace ananas::Server::HttpRequest
{
    namespace
    {
        constexpr int PollIntervalMs{10};
        constexpr size_t MaxResponseBytes{1 << 20};

        struct Address
        {
            juce::String host;
            juce::String port{"80"};
        };

        // Not valid: host empty.
        Address parseHost(const juce::String &text)
        {
            const auto trimmed{text.trim()};
            // Nothing that could end the line in the request's header.
            if (!trimmed.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_:")) return {};

            Address address;
            address.host = trimmed.upToFirstOccurrenceOf(":", false, false);
            if (trimmed.containsChar(':')) {
                address.port = trimmed.fromFirstOccurrenceOf(":", false, false);
                if (address.port.isEmpty() || !address.port.containsOnly("0123456789")) return {};
            }
            return address;
        }

        // A non-blocking socket, closed exactly once.
        class Socket
        {
        public:
            explicit Socket(const addrinfo &info)
                : fd(::socket(info.ai_family, info.ai_socktype, info.ai_protocol))
            {
                if (fd < 0) return;
                fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
                // Not inherited by processes the host starts.
                fcntl(fd, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
                const int one{1};
                setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
            }

            ~Socket()
            {
                if (fd >= 0) ::close(fd);
            }

            const int fd;

            JUCE_DECLARE_NON_COPYABLE(Socket)
        };

        bool isRetryable(const int error)
        {
            return error == EAGAIN || error == EWOULDBLOCK || error == EINTR;
        }
    }

    juce::String build(const Request &request)
    {
        const auto address{parseHost(request.host)};
        if (address.host.isEmpty()) return {};

        const auto credentials{juce::Base64::toBase64(request.username + ":" + request.password)};
        return "POST " + request.path + " HTTP/1.1\r\n"
               "Host: " + request.host.trim() + "\r\n"
               "Authorization: Basic " + credentials + "\r\n"
               "Content-Type: application/json\r\n"
               "Accept: */*\r\n"
               "Content-Length: " + juce::String{request.body.getNumBytesAsUTF8()} + "\r\n"
               "Connection: close\r\n\r\n" + request.body;
    }

    std::optional<juce::String> parse(const juce::MemoryBlock &response, const bool isClosed)
    {
        const std::string data{static_cast<const char *>(response.getData()), response.getSize()};

        const auto headerEnd{data.find("\r\n\r\n")};
        if (headerEnd == std::string::npos || data.compare(0, 5, "HTTP/") != 0) return std::nullopt;

        const auto lines{juce::StringArray::fromLines(juce::String::fromUTF8(data.c_str(), static_cast<int>(headerEnd)))};
        auto body{data.substr(headerEnd + 4)};

        auto contentLength{int64_t{-1}};
        auto isChunked{false};
        for (int i{1}; i < lines.size(); ++i) {
            const auto name{lines[i].upToFirstOccurrenceOf(":", false, false).trim()};
            const auto value{lines[i].fromFirstOccurrenceOf(":", false, false).trim()};
            if (name.equalsIgnoreCase("Content-Length") && value.isNotEmpty() && value.containsOnly("0123456789")) {
                contentLength = value.getLargeIntValue();
            } else if (name.equalsIgnoreCase("Transfer-Encoding") && value.containsIgnoreCase("chunked")) {
                isChunked = true;
            }
        }

        const auto toString{
            [](const std::string &s) { return juce::String::fromUTF8(s.data(), static_cast<int>(s.size())); }
        };

        if (isChunked) {
            std::string joined;
            size_t position{0};
            while (true) {
                const auto lineEnd{body.find("\r\n", position)};
                if (lineEnd == std::string::npos) return std::nullopt;

                // The size in hex, possibly followed by extensions.
                const auto sizeText{
                    toString(body.substr(position, lineEnd - position)).upToFirstOccurrenceOf(";", false, false).trim()
                };
                if (sizeText.isEmpty() || sizeText.length() > 8 || !sizeText.containsOnly("0123456789abcdefABCDEF")) return std::nullopt;

                const auto size{static_cast<size_t>(sizeText.getHexValue64())};
                if (size == 0) return toString(joined);

                position = lineEnd + 2;
                if (body.size() < position + size + 2) return std::nullopt;
                joined += body.substr(position, size);
                position += size + 2;
            }
        }

        if (contentLength >= 0) {
            if (static_cast<int64_t>(body.size()) < contentLength) return std::nullopt;
            return toString(body.substr(0, static_cast<size_t>(contentLength)));
        }

        // No length: until the connection is closed.
        if (!isClosed) return std::nullopt;
        return toString(body);
    }

    std::optional<juce::String> post(const Request &request, const int timeoutMs, const std::function<bool()> &shouldAbort)
    {
        const auto message{build(request)};
        if (message.isEmpty()) return std::nullopt;

        const auto address{parseHost(request.host)};
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        // Addresses don't need a lookup, which can't be aborted.
        hints.ai_flags = AI_NUMERICHOST;
        addrinfo *found{nullptr};
        if (getaddrinfo(address.host.toRawUTF8(), address.port.toRawUTF8(), &hints, &found) != 0) {
            hints.ai_flags = 0;
            if (getaddrinfo(address.host.toRawUTF8(), address.port.toRawUTF8(), &hints, &found) != 0) return std::nullopt;
        }
        const std::unique_ptr<addrinfo, decltype(&freeaddrinfo)> info{found, freeaddrinfo};

        const Socket socket{*info};
        if (socket.fd < 0) return std::nullopt;

        const auto start{juce::Time::getMillisecondCounter()};
        // False after the timeout, or if asked to abort.
        const auto waitUntilReady{
            [&](const short events)
            {
                while (!shouldAbort() && juce::Time::getMillisecondCounter() - start < static_cast<juce::uint32>(timeoutMs)) {
                    pollfd p{socket.fd, events, 0};
                    // Errors make it ready, too; the next call reports them.
                    if (::poll(&p, 1, PollIntervalMs) > 0) return true;
                }
                return false;
            }
        };

        if (::connect(socket.fd, info->ai_addr, info->ai_addrlen) != 0) {
            if (errno != EINPROGRESS && errno != EINTR) return std::nullopt;
            if (!waitUntilReady(POLLOUT)) return std::nullopt;

            int error{0};
            socklen_t length{sizeof(error)};
            if (getsockopt(socket.fd, SOL_SOCKET, SO_ERROR, &error, &length) != 0 || error != 0) return std::nullopt;
        }

#ifdef MSG_NOSIGNAL
        constexpr int sendFlags{MSG_NOSIGNAL};
#else
        constexpr int sendFlags{0};
#endif
        const auto *data{message.toRawUTF8()};
        for (size_t sent{0}, size{message.getNumBytesAsUTF8()}; sent < size;) {
            if (!waitUntilReady(POLLOUT)) return std::nullopt;
            const auto n{::send(socket.fd, data + sent, size - sent, sendFlags)};
            if (n < 0 && !isRetryable(errno)) return std::nullopt;
            if (n > 0) sent += static_cast<size_t>(n);
        }

        juce::MemoryBlock response;
        while (response.getSize() < MaxResponseBytes) {
            if (!waitUntilReady(POLLIN)) return std::nullopt;

            char buffer[4096];
            const auto n{::recv(socket.fd, buffer, sizeof(buffer), 0)};
            if (n < 0) {
                if (isRetryable(errno)) continue;
                return std::nullopt;
            }
            if (n == 0) return parse(response, true);

            response.append(buffer, static_cast<size_t>(n));
            if (auto body{parse(response, false)}) return body;
        }
        return std::nullopt;
    }
}
