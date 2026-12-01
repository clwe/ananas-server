#include <arpa/inet.h>
#include <poll.h>
#include "Server.h"
#include <AnanasUtils.h>
#include <AuthorityInfo.h>
#include "HttpRequest.h"
#include "ReceiveFrom.h"
#include <chrono>
#include <thread>
#include <cstring>

namespace ananas::Server
{
    namespace
    {
        int64_t getSteadyTimeNs()
        {
            return std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()
            ).count();
        }
    }

    Server::Server(const uint numChannelsToSend)
        : Server(std::vector<StreamConfig>{{Sockets::AudioSenderSocketParams, numChannelsToSend}})
    {
    }

    Server::Server(const std::vector<StreamConfig> &streamConfigs)
    {
        // Add all the threads; one audio sender per stream.
        for (const auto &config: streamConfigs) {
            auto &stream{*streams.emplace_back(std::make_unique<AudioStream>(config))};
            stream.sender = new AudioSender(config.socketParams, stream.fifo);
            threads.add(stream.sender);
        }
        timestampListener = new TimestampListener(Sockets::TimestampListenerSocketParams, switches);
        threads.add(timestampListener);
        threads.add(new ClientListener(Sockets::ClientListenerSocketParams, clients, modules));
        threads.add(new AuthorityListener(Sockets::AuthorityListenerSocketParams, authority));
        threads.add(new RebootSender(Sockets::RebootSenderSocketParams, clients));
        threads.add(new SwitchInspector(Threads::SwitchInspectorThreadParams, switches));
        interfaceMonitor = new InterfaceMonitor(Threads::InterfaceMonitorThreadParams, threads);
        threads.add(interfaceMonitor);

        // The server should listen for change messages sent by all threads.
        for (const auto &t: threads) {
            t->addChangeListener(this);
        }
    }

    Server::~Server()
    {
        releaseResources();

        for (const auto &t: threads) {
            t->removeChangeListener(this);
        }
    }

    void Server::prepareToPlay(const int samplesPerBlockExpected, const double sampleRate)
    {
        // Audio has stopped (at least briefly); the time since the last block
        // is no longer a reliable indication of that, so re-stamp when it
        // restarts.
        lastAudioBlockTimeNs = 0;
        resyncOnNextBlock = true;
        audioSampleRate = sampleRate;

        for (const auto &stream: streams) {
            stream->fifo.prepare(std::max(Constants::FifoCapacityFrames, Constants::FifoCapacityBlocks * samplesPerBlockExpected));
            // With the audio sender prepared, and memory allocated to its
            // AudioPacket member, it's safe to start the thread; prepare()
            // does that.
            stream->sender->prepare(stream->config.numChannels, samplesPerBlockExpected, sampleRate);
        }

        for (const auto &t: threads) {
            if (dynamic_cast<AudioSender *>(t) == nullptr) {
                t->startThread();
            }
        }
    }

    void Server::releaseResources()
    {
        for (const auto &t: threads) {
            if (t->isThreadRunning()) {
                if (auto *s = dynamic_cast<AudioSender *>(t)) {
                    // The sender thread overrides stopThread, so handle it
                    // separately.
                    s->stopThread(t->getTimeout());
                } else {
                    // Stop all the other threads as normal.
                    t->stopThread(t->getTimeout());
                }
            }
        }
    }

    void Server::getNextAudioBlock(const juce::AudioSourceChannelInfo &bufferToFill)
    {
        beginAudioBlock(bufferToFill.numSamples);
        writeStream(0, *bufferToFill.buffer);
    }

    void Server::beginAudioBlock(const int numSamples)
    {
        const auto nowNs{getSteadyTimeNs()};
        const auto timeSinceLastBlockNs{lastAudioBlockTimeNs > 0 ? nowNs - lastAudioBlockTimeNs : 0};
        lastAudioBlockTimeNs = nowNs;

        const auto timebaseChanged{timestampListener->hasTimebaseChanged()};
        const auto blockDurationNs{
            audioSampleRate > 0 ? static_cast<int64_t>(numSamples * Constants::NSPS / audioSampleRate) : 0
        };
        const auto gapThresholdNs{std::max(Constants::AudioGapThresholdNs, Constants::AudioGapThresholdBlocks * blockDurationNs)};
        const auto resumedAfterGap{timeSinceLastBlockNs > gapThresholdNs};
        const auto restarted{resyncOnNextBlock.exchange(false)};

        // Estimate the current PTP time from the latest Sync and the time
        // elapsed since it arrived.
        const auto ts{timestampListener->getTimestamp()};
        blockHasPtpTime = ts.receiveTimeNs > 0;
        blockPtpTimeNs = ts.ptpTimeNs + (nowNs - ts.receiveTimeNs);

        // If packet timestamps are no longer continuous with PTP time,
        // re-stamp now rather than waiting for them to be found off.
        blockForcesResync = timebaseChanged || resumedAfterGap || restarted;

        if (blockHasPtpTime) {
            if (resumedAfterGap) {
                std::cout << "Audio resumed after " << timeSinceLastBlockNs / 1'000'000 << " ms." << std::endl;
            } else if (restarted) {
                std::cout << "Audio restarted." << std::endl;
            }
        }
    }

    void Server::writeStream(const size_t streamIndex, const juce::AudioBuffer<float> &buffer)
    {
        if (streamIndex >= streams.size()) return;

        auto &stream{*streams[streamIndex]};
        if (!stream.active.load()) return;

        if (blockHasPtpTime) {
            // Check the packet timestamp against the current PTP time, or
            // re-stamp.
            const auto streamResync{stream.resyncOnNextBlock.exchange(false)};
            stream.sender->setPacketTime(blockPtpTimeNs, blockForcesResync || streamResync);
        }

        stream.fifo.write(&buffer);
    }

    void Server::setStreamActive(const size_t streamIndex, const bool shouldBeActive)
    {
        if (streamIndex >= streams.size()) return;

        auto &stream{*streams[streamIndex]};
        if (stream.active.exchange(shouldBeActive) != shouldBeActive) {
            std::cout << juce::String{stream.config.socketParams.name} << (shouldBeActive ? " active." : " inactive.") << std::endl;
            if (shouldBeActive) {
                stream.resyncOnNextBlock = true;
            }
        }
    }

    bool Server::isStreamActive(const size_t streamIndex) const
    {
        return streamIndex < streams.size() && streams[streamIndex]->active.load();
    }

    size_t Server::getNumStreams() const
    {
        return streams.size();
    }

    void Server::changeListenerCallback(ChangeBroadcaster *source)
    {
        // If one of the threads announces a change, broadcast that change to
        // any listeners.
        sendChangeMessage();
    }

    bool Server::isConnected() const
    {
        return std::all_of(threads.begin(), threads.end(), [](const AnanasThread *t)
        {
            return t->isConnected();
        });
    }

    juce::String Server::getInterfaceProblem() const
    {
        return interfaceMonitor->getProblem();
    }

    ClientList *Server::getClientList()
    {
        return &clients;
    }

    ModuleList *Server::getModuleList()
    {
        return &modules;
    }

    AuthorityInfo *Server::getAuthority()
    {
        return &authority;
    }

    SwitchList *Server::getSwitches()
    {
        return &switches;
    }


    //==========================================================================

    Server::AnanasThread::AnanasThread(const Utils::ThreadParams &p)
        : Thread(p.name), timeoutMs(p.timeoutMs)
    {
    }

    void Server::AnanasThread::run()
    {
        while (!connect() && !threadShouldExit()) {
            for (uint i{0}; i < Constants::ThreadConnectWaitIterations && !threadShouldExit(); ++i)
                wait(Constants::ThreadConnectWaitIntervalMs);
        }

        if (!threadShouldExit()) {
            connected = true;
            runImpl();
        }
    }

    int Server::AnanasThread::getTimeout() const
    {
        return timeoutMs;
    }

    bool Server::AnanasThread::isConnected() const
    {
        return connected;
    }

    //==========================================================================

    Server::UDPMulticastThread::UDPMulticastThread(const Utils::ThreadSocketParams &p)
        : AnanasThread(p),
          ip(p.ip),
          localPort(p.localPort)
    {
    }

    Server::UDPMulticastThread::~UDPMulticastThread()
    {
        socket.leaveMulticast(ip);
        socket.shutdown();
    }

    bool Server::UDPMulticastThread::connect()
    {
        if (-1 == socket.getBoundPort()) {
            if (!socket.setEnablePortReuse(true)) {
                errors.report(getThreadName() + " failed to set socket port reuse: " + juce::String{strerror(errno)});
                sendChangeMessage();
                return false;
            }

            if (!socket.bindToPort(localPort, Utils::Strings::LocalInterfaceIP)) {
                errors.report(getThreadName() + " failed to bind socket to port: " + juce::String{strerror(errno)});
                sendChangeMessage();
                return false;
            }

            if (!joinMulticastGroup(socket.getRawSocketHandle(), ip, Utils::Strings::LocalInterfaceIP, false)) {
                errors.report(getThreadName() + " failed to join multicast group: " + juce::String{strerror(errno)});
                sendChangeMessage();
                return false;
            }

            socket.setMulticastLoopbackEnabled(false);
            socket.waitUntilReady(false, 1000);
        }

        sendChangeMessage();
        return true;
    }

    void Server::UDPMulticastThread::joinMulticastGroups(const bool renew)
    {
        // Otherwise it's about to connect.
        if (connected) {
            joinMulticastGroup(socket.getRawSocketHandle(), ip, Utils::Strings::LocalInterfaceIP, renew);
        }
    }

    //==========================================================================

    Server::SenderThread::SenderThread(const Utils::SenderThreadSocketParams &p)
        : UDPMulticastThread(p),
          remotePort(p.remotePort)
    {
    }

    //==========================================================================

    Server::AudioSender::AudioSender(const Utils::SenderThreadSocketParams &p, Fifo &fifo)
        : SenderThread(p),
          fifo(fifo)
    {
    }

    bool Server::AudioSender::prepare(const uint numChannels, const int samplesPerBlockExpected, const double sampleRate)
    {
        juce::ignoreUnused(sampleRate);

        audioBlockSamples = samplesPerBlockExpected;

        packet.prepare(numChannels, Constants::FramesPerPacket, sampleRate);

        // Packets are sent at regular intervals (one per packet duration), so
        // ask the OS to wake this thread on time; it sleeps in between. Fall
        // back to a normal thread if that's not permitted.
        if (isThreadRunning()) return true;
        return startRealtimeThread(juce::Thread::RealtimeOptions{}.withPeriodMs(packet.getDurationNs() / 1e6)) || startThread();
    }

    void Server::AudioSender::setPacketTime(const int64_t ptpTimeNs, const bool force)
    {
        packet.setTime(ptpTimeNs, force);
    }

    int64_t Server::AudioSender::getPacketTime() const
    {
        return packet.getTime();
    }

    bool Server::AudioSender::stopThread(const int timeOutMilliseconds)
    {
        fifo.abortRead();
        return Thread::stopThread(timeOutMilliseconds);
    }

    void Server::AudioSender::runImpl()
    {
        std::cout << getThreadName() << " sending audio packets..." << std::endl << std::flush;

        // Send packets evenly spaced at the audio rate, rather than each host
        // block as a burst. Clients drain their Ethernet receive ring (only a
        // few frames deep) from their main loop, which gets little time while
        // their DSP runs; a burst of packets overflows it and packets are lost,
        // e.g. 16 packets per host block at 256 frames.
        const auto packetDurationNs{packet.getDurationNs()};
        auto nextSendTimeNs{static_cast<double>(getSteadyTimeNs())};
        auto numDroppedFramesReported{fifo.getNumDroppedFrames()};
        auto lastDropReportTimeNs{0.};

        while (!threadShouldExit()) {
            // Read from the fifo into the packet.
            fifo.read(packet.getAudioData(), Constants::FramesPerPacket);
            if (threadShouldExit()) break;
            // Write the header to the packet.
            packet.writeHeader();

            const auto nowNs{static_cast<double>(getSteadyTimeNs())};

            if (nowNs - nextSendTimeNs > packetDurationNs) {
                // Behind schedule, e.g. audio arrived late or after a pause;
                // restart the schedule rather than catching up in a burst.
                nextSendTimeNs = nowNs;
            } else if (nowNs < nextSendTimeNs) {
                std::this_thread::sleep_for(std::chrono::nanoseconds(static_cast<int64_t>(nextSendTimeNs - nowNs)));
            }

            // Write the packet to the socket.
            socket.write(ip, remotePort, packet.getData(), static_cast<int>(packet.getSize()));

            if (const auto dropped{fifo.getNumDroppedFrames()}; dropped != numDroppedFramesReported &&
                                                               nowNs - lastDropReportTimeNs > Constants::NSPS) {
                std::cerr << "Audio FIFO full: " << dropped - numDroppedFramesReported << " frames discarded." << std::endl;
                numDroppedFramesReported = dropped;
                lastDropReportTimeNs = nowNs;
            }

            const auto isBacklogged{fifo.getNumReady() > audioBlockSamples + static_cast<int>(Constants::FramesPerPacket)};
            nextSendTimeNs += packetDurationNs * (isBacklogged ? Constants::PacketCatchUpIntervalFactor : 1.);
        }

        std::cout << getThreadName() << " stopping." << std::endl;
    }

    //==========================================================================

    Server::AnnouncementListenerThread::AnnouncementListenerThread(
        const Utils::ListenerThreadSocketParams &p
    ) : UDPMulticastThread(p)
    {
    }

    bool Server::AnnouncementListenerThread::connect()
    {
        if (-1 == socket.getBoundPort() && !openMulticastSocket(socket, localPort)) {
            sendChangeMessage();
            return false;
        }

        sendChangeMessage();
        return true;
    }

    bool Server::AnnouncementListenerThread::openMulticastSocket(juce::DatagramSocket &socketToOpen, const int port)
    {
        // JUCE doesn't handle multicast in a manner that's compatible with
        // reading multicast packets on a specific interface...

        // ...(it's probably not necessary to allow port-reuse, but what the
        // hell)...
        if (!socketToOpen.setEnablePortReuse(true)) {
            errors.report(getThreadName() + " failed to set socket port reuse: " + juce::String{strerror(errno)});
            return false;
        }

        // ...bind the relevant port to ALL interfaces (INADDR_ANY) by not
        // specifying a local interface here...
        if (!socketToOpen.bindToPort(port)) {
            errors.report(getThreadName() + " failed to bind socket to port " + juce::String{port} + ": " + juce::String{strerror(errno)});
            return false;
        }

        // ...then join the appropriate multicast group on the relevant
        // interface (i.e. a manually-configured ethernet connection).
        if (!joinMulticastGroup(socketToOpen.getRawSocketHandle(), ip, Utils::Strings::LocalInterfaceIP, false)) {
            errors.report(getThreadName() + " failed to add multicast membership: " + juce::String{strerror(errno)});
            return false;
        }

        socketToOpen.setMulticastLoopbackEnabled(false);
        return true;
    }

    void Server::AnnouncementListenerThread::runImpl()
    {
        std::cout << getThreadName() << " listening..." << std::endl << std::flush;

        while (!threadShouldExit()) {
            if (socket.waitUntilReady(true, timeoutMs)) {
                if (threadShouldExit()) break;

                const auto bytesRead{receiveFrom(socket.getRawSocketHandle(), buffer, Constants::ListenerBufferSize, senderIP)};

                if (bytesRead > 0) {
                    numBytesRead = bytesRead;
                    handlePacket();
                } else if (bytesRead < 0) {
                    std::cerr << getThreadName() << ": error reading from socket: " << strerror(errno) << std::endl;
                }
            }
        }

        std::cout << getThreadName() << " stopping." << std::endl;
    }

    //==============================================================================

    Server::TimestampListener::TimestampListener(
        const Utils::ListenerThreadSocketParams &p,
        SwitchList &switches
    ) : AnnouncementListenerThread(p),
        switches(switches)
    {
    }

    bool Server::TimestampListener::hasTimebaseChanged()
    {
        return timebaseChanged.exchange(false, std::memory_order_acquire);
    }

    Server::TimestampListener::Timestamp Server::TimestampListener::getTimestamp() const noexcept
    {
        Timestamp ts;
        uint32_t before, after;

        do {
            before = sequence.load(std::memory_order_acquire);
            ts.ptpTimeNs = publishedPtpTimeNs.load(std::memory_order_relaxed);
            ts.receiveTimeNs = publishedReceiveTimeNs.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            after = sequence.load(std::memory_order_relaxed);
        } while (before != after || (before & 1) != 0);

        return ts;
    }

    bool Server::TimestampListener::connect()
    {
        if (-1 == eventSocket.getBoundPort() && !openMulticastSocket(eventSocket, Sockets::PTPEventPort)) {
            std::cerr << getThreadName() << ": no PTP Sync messages; using the arrival of Follow_Ups." << std::endl;
        }

        return AnnouncementListenerThread::connect();
    }

    void Server::TimestampListener::joinMulticastGroups(const bool renew)
    {
        AnnouncementListenerThread::joinMulticastGroups(renew);
        if (connected && eventSocket.getBoundPort() != -1) {
            joinMulticastGroup(eventSocket.getRawSocketHandle(), ip, Utils::Strings::LocalInterfaceIP, renew);
        }
    }

    void Server::TimestampListener::runImpl()
    {
        std::cout << getThreadName() << " listening..." << std::endl << std::flush;

        // A negative descriptor (no event socket) is ignored by poll().
        const auto eventFd{eventSocket.getBoundPort() == -1 ? -1 : eventSocket.getRawSocketHandle()};
        pollfd fds[]{{eventFd, POLLIN, 0}, {socket.getRawSocketHandle(), POLLIN, 0}};

        while (!threadShouldExit()) {
            if (::poll(fds, 2, timeoutMs) <= 0 || threadShouldExit()) continue;

            // Syncs first: if both are waiting, the Follow_Up needs its Sync.
            while (eventFd >= 0 && eventSocket.waitUntilReady(true, 0) == 1) {
                const auto size{receiveFrom(eventFd, buffer, Constants::ListenerBufferSize, senderIP)};
                if (size <= 0) break;
                timebase.handleEvent(buffer, size, getSteadyTimeNs());
            }

            while (socket.waitUntilReady(true, 0) == 1) {
                numBytesRead = receiveFrom(socket.getRawSocketHandle(), buffer, Constants::ListenerBufferSize, senderIP);
                if (numBytesRead <= 0) break;
                handlePacket();
            }
        }

        std::cout << getThreadName() << " stopping." << std::endl;
    }

    void Server::TimestampListener::publish(const bool isNewTimebase)
    {
        const auto &current{timebase.get()};
        const auto seq{sequence.load(std::memory_order_relaxed)};
        sequence.store(seq + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        publishedPtpTimeNs.store(current.ptpTimeNs, std::memory_order_relaxed);
        publishedReceiveTimeNs.store(current.localTimeNs, std::memory_order_relaxed);
        sequence.store(seq + 2, std::memory_order_release);

        if (isNewTimebase) {
            timebaseChanged.store(true, std::memory_order_release);
        }
    }

    void Server::TimestampListener::checkForRandomTimes(const PtpTimebase::Result &result)
    {
        const auto hasTime{result.timestamp.localTimeNs != 0};
        // Neither a time nor an impossible one, e.g. an Announce.
        if (!hasTime && !result.isTimeInvalid) return;

        const auto shouldReset{
            watchdog.update(hasTime ? std::optional{result.timestamp.ptpTimeNs} : std::nullopt,
                            hasTime ? result.timestamp.localTimeNs : getSteadyTimeNs())
        };
        if (!shouldReset) return;

        std::cerr << senderIP << " sends random PTP times; ";
        if (switches.requestPtpResetByAddress(senderIP)) {
            std::cerr << "resetting PTP (" << watchdog.getNumResets() << " of " << PtpWatchdog::MaxResets << ")." << std::endl;
        } else {
            std::cerr << "PTP can't be reset: the switch isn't in the list, or has no login." << std::endl;
        }
    }

    void Server::TimestampListener::handlePacket()
    {
        using Type = PtpTimebase::Result::Type;

        const auto hadTimebase{timebase.get().localTimeNs != 0};
        const auto result{timebase.handleGeneral(buffer, numBytesRead, getSteadyTimeNs())};
        const auto errorMs{static_cast<double>(result.errorNs) / 1e6};

        checkForRandomTimes(result);

        switch (result.type) {
            case Type::nothing:
                break;

            case Type::accepted:
                if (std::abs(result.errorNs) > Constants::PTPOutlierThresholdNs) {
                    std::cout << "PTP time corrected by " << errorMs << " ms." << std::endl;
                }
                publish(false);
                break;

            case Type::newTimebase:
                if (hadTimebase) {
                    std::cout << "PTP time from " << senderIP << " changed by " << errorMs / 1e3 <<
                            " s; accepting the new time base." << std::endl;
                }
                publish(true);
                break;

            case Type::ignored:
                if (result.reason != nullptr) {
                    std::cerr << "Ignoring PTP Follow_Up from " << senderIP << ": " << result.reason << "." << std::endl;
                } else {
                    std::cerr << "Ignoring a PTP time from " << senderIP << ", " << std::abs(errorMs) << " ms too "
                            << (result.errorNs < 0 ? "late" : "early") << "." << std::endl;
                }
                break;
        }
    }

    //==============================================================================

    Server::ClientListener::ClientListener(
        const Utils::ListenerThreadSocketParams &p,
        ClientList &clients,
        ModuleList &modules
    ) : AnnouncementListenerThread(p),
        clients(clients),
        modules(modules)
    {
    }

    void Server::ClientListener::handlePacket()
    {
        // Firmware that predates numSources/numSpeakers sends a shorter packet;
        // copy only what arrived, so the missing fields stay 0 ("not reported")
        // rather than holding stale bytes from a previous packet.
        if (numBytesRead < static_cast<int>(LegacyClientAnnouncePacketSize)) return;

        ClientAnnouncePacket packet{};
        std::memcpy(&packet, buffer, std::min(sizeof(packet), static_cast<size_t>(numBytesRead)));

        clients.handlePacket(senderIP, packet);
        modules.handlePacket(senderIP, packet);
    }

    //==============================================================================

    Server::AuthorityListener::AuthorityListener(
        const Utils::ListenerThreadSocketParams &p,
        AuthorityInfo &authority
    ) : AnnouncementListenerThread(p),
        authority(authority)
    {
    }

    void Server::AuthorityListener::handlePacket()
    {
        authority.handlePacket(senderIP, reinterpret_cast<AuthorityAnnouncePacket *>(buffer));
    }

    //==========================================================================

    Server::RebootSender::RebootSender(
        const Utils::SenderThreadSocketParams &p,
        ClientList &clients
    ): SenderThread(p),
       clients(clients)
    {
    }

    void Server::RebootSender::runImpl()
    {
        while (!threadShouldExit()) {
            if (clients.takeRebootRequest()) {
                socket.write(ip, remotePort, nullptr, 0);
            }

            // Wait 1 second, but check for thread exit every 100ms
            for (int i = 0; i < 10 && !threadShouldExit(); ++i)
                wait(100);
        }
    }

    //==========================================================================

    Server::SwitchInspector::SwitchInspector(
        const Utils::ThreadParams &p,
        SwitchList &switches
    ) : AnanasThread(p),
        switches(switches)
    {
    }

    void Server::SwitchInspector::runImpl()
    {
        std::cout << getThreadName() <<  " inspecting..." << std::endl << std::flush;

        while (!threadShouldExit()) {
            for (const auto &s: switches.getEntries()) {
                // Skip incomplete entries, e.g. a newly added row.
                if (s.ip.isEmpty() || s.username.isEmpty() || s.password.isEmpty()) continue;

                juce::var jsonData{new juce::DynamicObject};
                juce::var response;

                if (threadShouldExit()) break;

                if (switches.takePtpResetRequest(s.id)) {
                    // Disabling and re-enabling PTP belong together: once
                    // started, finish both, even if asked to stop meanwhile.
                    jsonData.getDynamicObject()->setProperty("numbers", "0");
                    response = request(s.ip, s.username, s.password, Constants::SwitchDisablePtpPath, juce::JSON::toString(jsonData), true);
                    switches.handleResponse(s.id, response);
                    // PTP mustn't stay disabled, so try again if this fails.
                    for (int attempt{0}; attempt < Constants::SwitchEnablePtpAttempts; ++attempt) {
                        response = request(s.ip, s.username, s.password, Constants::SwitchEnablePtpPath, juce::JSON::toString(jsonData), true);
                        switches.handleResponse(s.id, response);
                        // It answers with an empty array.
                        if (response.isArray()) break;
                        juce::Thread::sleep(500);
                    }
                    if (!response.isArray()) {
                        std::cerr << "Couldn't enable PTP again on switch " << s.ip << "; please check it." << std::endl;
                    }
                } else {
                    jsonData.getDynamicObject()->setProperty("numbers", "0");
                    jsonData.getDynamicObject()->setProperty("once", "");
                    response = request(s.ip, s.username, s.password, Constants::SwitchMonitorPtpPath, juce::JSON::toString(jsonData));
                    // A request ended because the thread is stopping isn't a
                    // switch error; don't report it as one.
                    if (threadShouldExit()) break;
                    switches.handleResponse(s.id, response);
                }
            }

            // Wait 1 second, but check for thread exit every 100ms
            for (int i = 0; i < 10 && !threadShouldExit(); ++i)
                wait(100);
        }

        std::cout << getThreadName() << " stopping." << std::endl;
    }

    bool Server::SwitchInspector::connect()
    {
        sendChangeMessage();
        return true;
    }

    juce::var Server::SwitchInspector::request(const juce::String &ip,
                                               const juce::String &username,
                                               const juce::String &password,
                                               const juce::StringRef &path,
                                               const juce::String &postData,
                                               const bool evenWhenStopping) const
    {
        const auto response{
            HttpRequest::post({ip, path.text, username, password, postData},
                              Constants::SwitchInspectorRequestTimeoutS * 1000,
                              [this, evenWhenStopping] { return threadShouldExit() && !evenWhenStopping; })
        };
        return response ? juce::JSON::parse(*response) : juce::var{};
    }

    //==========================================================================

    Server::InterfaceMonitor::InterfaceMonitor(const Utils::ThreadParams &p, const juce::OwnedArray<AnanasThread> &threads)
        : AnanasThread(p),
          threads(threads)
    {
    }

    bool Server::InterfaceMonitor::connect()
    {
        sendChangeMessage();
        return true;
    }

    juce::String Server::InterfaceMonitor::getProblem() const
    {
        const juce::ScopedLock sl{lock};
        return problem;
    }

    void Server::InterfaceMonitor::runImpl()
    {
        while (!threadShouldExit()) {
            const juce::String address{Utils::Strings::LocalInterfaceIP};
            const auto found{findLocalInterfaces(address)};
            const auto action{watcher.update(found, juce::Time::getMillisecondCounter())};

            const auto newProblem{
                describeInterfaceProblem(found, found.empty() ? findEthernetAdapters(address) : std::vector<EthernetAdapter>{},
                                         address, Utils::Strings::LocalInterfaceSubnetMask)
            };
            if (newProblem != getProblem()) {
                std::cout << (newProblem.isEmpty() ? juce::String{"The network interface is fine"} : newProblem) << "." << std::endl;
                const juce::ScopedLock sl{lock};
                problem = newProblem;
            }

            if (action != LocalInterfaceWatcher::Action::nothing) {
                for (auto *t: threads) {
                    if (auto *udp{dynamic_cast<UDPMulticastThread *>(t)}) {
                        udp->joinMulticastGroups(action == LocalInterfaceWatcher::Action::renew);
                    }
                }
            }

            wait(IntervalMs);
        }
    }
}
