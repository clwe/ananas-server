#include <HttpRequest.h>
#include <atomic>
#include <csignal>
#include <sys/socket.h>

namespace HttpRequest = ananas::Server::HttpRequest;

namespace
{
    std::optional<juce::String> parse(const juce::String &text, const bool isClosed = false)
    {
        return HttpRequest::parse({text.toRawUTF8(), text.getNumBytesAsUTF8()}, isClosed);
    }

    // Answers one connection, in pieces, then closes it.
    class OneShotServer final : public juce::Thread
    {
    public:
        explicit OneShotServer(juce::StringArray piecesToSend, const int delay = 0)
            : Thread("Test server"), pieces(std::move(piecesToSend)), delayMs(delay)
        {
            listener.createListener(0, "127.0.0.1");
            port = listener.getBoundPort();
            startThread();
        }

        ~OneShotServer() override
        {
            signalThreadShouldExit();
            listener.close();
            stopThread(2000);
        }

        void run() override
        {
            const std::unique_ptr<juce::StreamingSocket> client{listener.waitForNextConnection()};
            if (client == nullptr) return;
            // The client may be gone already when this writes.
#ifdef SO_NOSIGPIPE
            const int one = 1;
            setsockopt(client->getRawSocketHandle(), SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#else
            std::signal(SIGPIPE, SIG_IGN);
#endif
            char buffer[4096];
            if (client->waitUntilReady(true, 1000) > 0) {
                const auto n = client->read(buffer, sizeof(buffer), false);
                received = juce::String::fromUTF8(buffer, juce::jmax(0, n));
            }
            for (const auto &piece: pieces) {
                wait(delayMs);
                client->write(piece.toRawUTF8(), static_cast<int>(piece.getNumBytesAsUTF8()));
            }
            hasFinished = true;
        }

        [[nodiscard]] juce::String getHost() const { return "127.0.0.1:" + juce::String{port}; }

        juce::StreamingSocket listener;
        juce::StringArray pieces;
        int delayMs;
        int port = 0;
        juce::String received;
        std::atomic<bool> hasFinished{false};
    };
}

class HttpRequestTests final : public juce::UnitTest
{
public:
    HttpRequestTests() : UnitTest("HttpRequest", "Server") {}

    void runTest() override
    {
        const auto never = [] { return false; };

        beginTest("The request");
        {
            const auto text = HttpRequest::build({"192.168.10.1", "/rest/x", "admin", "geheim", R"({"numbers":"0"})"});
            expect(text.startsWith("POST /rest/x HTTP/1.1\r\n"));
            expect(text.contains("\r\nHost: 192.168.10.1\r\n"));
            expect(text.contains("\r\nAuthorization: Basic YWRtaW46Z2VoZWlt\r\n"));
            expect(text.contains("\r\nContent-Length: 15\r\n"));
            expect(text.endsWith("\r\n\r\n{\"numbers\":\"0\"}"));
            // The length is in bytes.
            expect(HttpRequest::build({"a", "/", "", "", juce::String::fromUTF8("\xc3\xa4")}).contains("Content-Length: 2\r\n"));
        }

        beginTest("Hosts that aren't valid");
        for (const auto *host: {"", "a b", "a\r\nX: y", "a:b", "a:", "http://a", "a/b"}) {
            expect(HttpRequest::build({host, "/", "", "", ""}).isEmpty(), host);
            expect(!HttpRequest::post({host, "/", "", "", ""}, 100, never).has_value());
        }

        beginTest("Responses with a length, in chunks, and until the connection closes");
        {
            const juce::String ok{"HTTP/1.1 200 OK\r\n"};
            expect(parse(ok + "Content-Length: 2\r\n\r\n[]") == juce::String{"[]"});
            expect(parse(ok + "content-length: 2\r\n\r\n[]more") == juce::String{"[]"});
            expect(parse(ok + "Content-Length: 0\r\n\r\n") == juce::String{});
            expect(parse(ok + "Transfer-Encoding: chunked\r\n\r\n3\r\n[1,\r\nA;x=y\r\n2,3,4,5,6]\r\n0\r\n\r\n")
                   == juce::String{"[1,2,3,4,5,6]"});
            expect(parse(ok + "\r\n[1]", true) == juce::String{"[1]"});
            // Errors have a body too.
            expect(parse("HTTP/1.1 401 Unauthorized\r\nContent-Length: 13\r\n\r\n{\"error\":401}") == juce::String{"{\"error\":401}"});
        }

        beginTest("Incomplete or invalid responses");
        {
            const juce::String ok{"HTTP/1.1 200 OK\r\n"};
            for (const auto closed: {false, true}) {
                expect(!parse("", closed));
                expect(!parse("HTTP/1.1 200 OK\r\nContent-Le", closed));
                expect(!parse("SSH-2.0-ROSSSH\r\n\r\n", closed));
                expect(!parse(ok + "Content-Length: 5\r\n\r\n[]", closed));
                expect(!parse(ok + "Transfer-Encoding: chunked\r\n\r\n5\r\n[]", closed));
                expect(!parse(ok + "Transfer-Encoding: chunked\r\n\r\nxyz\r\n[]\r\n0\r\n\r\n", closed));
                expect(!parse(ok + "Transfer-Encoding: chunked\r\n\r\nFFFFFFFFFFFFFFFFF\r\n[]\r\n", closed));
            }
            expect(!parse(ok + "\r\n[1]", false));
        }

        beginTest("Over a connection, in several pieces");
        {
            OneShotServer server{{"HTTP/1.1 200 OK\r\nContent-", "Length: 9\r\n\r\n[1,", "2,3,4]"}, 30};
            const auto body = HttpRequest::post({server.getHost(), "/p", "u", "p", "{}"}, 2000, never);
            expect(body.has_value() && *body == "[1,2,3,4]");
            expect(server.received.startsWith("POST /p HTTP/1.1\r\n") && server.received.endsWith("{}"));
        }

        const auto measure = [](const std::function<void()> &f)
        {
            const auto start = juce::Time::getMillisecondCounter();
            f();
            return static_cast<int>(juce::Time::getMillisecondCounter() - start);
        };

        beginTest("Timeout, also if bytes keep trickling in");
        {
            juce::StringArray trickle;
            for (int i = 0; i < 30; ++i) trickle.add(" ");
            OneShotServer server{trickle, 50};
            std::optional<juce::String> body;
            const auto ms = measure([&] { body = HttpRequest::post({server.getHost(), "/", "", "", ""}, 300, never); });
            expect(!body);
            expect(ms >= 290 && ms < 500, juce::String{ms});
        }

        beginTest("Abort");
        {
            OneShotServer server{{"HTTP/1.1 200 OK\r\n"}, 1500};
            const auto start = juce::Time::getMillisecondCounter();
            const auto ms = measure([&]
            {
                HttpRequest::post({server.getHost(), "/", "", "", ""}, 1000,
                                  [&] { return juce::Time::getMillisecondCounter() - start > 100; });
            });
            expect(ms >= 95 && ms < 200, juce::String{ms});
        }

        beginTest("Nothing listening, and an address that doesn't answer");
        {
            int closedPort;
            {
                juce::StreamingSocket s;
                s.createListener(0, "127.0.0.1");
                closedPort = s.getBoundPort();
            }
            expect(!HttpRequest::post({"127.0.0.1:" + juce::String{closedPort}, "/", "", "", ""}, 500, never));
            // TEST-NET-1: not routed anywhere.
            const auto ms = measure([&] { expect(!HttpRequest::post({"192.0.2.1", "/", "", "", ""}, 300, never)); });
            expect(ms < 500, juce::String{ms});
        }

        beginTest("The other side closes without answering");
        {
            OneShotServer server{{}};
            expect(!HttpRequest::post({server.getHost(), "/", "", "", ""}, 1000, never));
        }
    }
};

static HttpRequestTests httpRequestTests;
