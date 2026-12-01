#ifndef ANANASHTTPREQUEST_H
#define ANANASHTTPREQUEST_H

#include <juce_core/juce_core.h>
#include <functional>
#include <optional>

namespace ananas::Server
{
    /**
     * A minimal HTTP client for the switch's REST API: plain HTTP on the local
     * network, JSON in and out.
     */
    namespace HttpRequest
    {
        struct Request
        {
            // Address or name, with an optional port ("192.168.10.1:8080").
            juce::String host;
            juce::String path;
            juce::String username;
            juce::String password;
            // JSON.
            juce::String body;
        };

        // The POST request as sent; empty if the host isn't valid.
        juce::String build(const Request &request);

        /**
         * The body of a response, whatever its status (errors have a JSON body
         * too). Nothing if the response is incomplete, or not HTTP.
         * @param isClosed Whether the other side has closed the connection,
         * which ends a response that doesn't state its length.
         */
        std::optional<juce::String> parse(const juce::MemoryBlock &response, bool isClosed);

        /**
         * Sends a request and waits for the response.
         * @param timeoutMs For all of it, connecting included; looking up a
         * host name (rather than an address) comes on top.
         * @param shouldAbort Asked every few milliseconds; gives up if true.
         * @return Nothing if there was no (complete) response.
         */
        std::optional<juce::String> post(const Request &request, int timeoutMs, const std::function<bool()> &shouldAbort);
    }
}

#endif //ANANASHTTPREQUEST_H
