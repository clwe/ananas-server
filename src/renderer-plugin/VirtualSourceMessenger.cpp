#include "VirtualSourceMessenger.h"
#include <AnanasUtils.h>
#include "WFSUtils.h"

namespace ananas::WFS
{
    VirtualSourceMessenger::VirtualSourceMessenger(
        const ananas::Utils::SenderThreadSocketParams &p,
        juce::AudioProcessorValueTreeState &apvts
    )
        : Thread(p.name),
          ip(p.ip),
          localPort(p.localPort),
          remotePort(p.remotePort),
          state(apvts)
    {
        for (uint n{0}; n < Constants::NumSources; ++n) {
            for (const auto axis: {SourcePositionAxis::X, SourcePositionAxis::Y}) {
                const auto id{Params::getVirtualSourcePositionParamID(n, axis)};
                positions.add(id);
                state.addParameterListener(id, this);
            }
        }
        // Limit the rate of source position updates and their corresponding OSC
        // sends, to thirty per second.
        startTimerHz(30);
    }

    VirtualSourceMessenger::~VirtualSourceMessenger()
    {
        stopTimer();
        for (uint n{0}; n < Constants::NumSources; ++n) {
            state.removeParameterListener(Params::getVirtualSourcePositionParamID(n, SourcePositionAxis::X), this);
            state.removeParameterListener(Params::getVirtualSourcePositionParamID(n, SourcePositionAxis::Y), this);
        }
    }

    bool VirtualSourceMessenger::connect()
    {
        // The thread is started again whenever the host prepares to play.
        if (connected) return true;

        if (socket.getBoundPort() < 0 && !socket.bindToPort(localPort, ananas::Utils::Strings::LocalInterfaceIP)) {
            errors.report(juce::String{"WFS Messenger failed to bind to port: "} + juce::String{std::strerror(errno)});
            return false;
        }

        if (!connectToSocket(socket, ip, remotePort)) {
            errors.report(juce::String{"WFS Messenger failed to connect to socket: "} + juce::String{std::strerror(errno)});
            return false;
        }

        connected = true;
        return true;
    }

    void VirtualSourceMessenger::run()
    {
        while (!connect() && !threadShouldExit()) {
            for (int i = 0; i < 50 && !threadShouldExit(); ++i)
                sleep(100);
        }
    }

    void VirtualSourceMessenger::parameterChanged(const juce::String &parameterID, float newValue)
    {
        // Map the virtual source co-ordinate onto the source area.
        const auto area{sourceArea.load()};
        if (parameterID.endsWith("x")) {
            newValue = area.toMetres({newValue, 0.f}).x;
        } else {
            newValue = area.toMetres({0.f, newValue}).y;
        }

        // Indicate that a parameter change message should be sent at the next
        // timer callback.
        positions.set(parameterID, newValue);
    }

    void VirtualSourceMessenger::setSourceArea(const SourceArea &area)
    {
        sourceArea.store(area);
    }

    void VirtualSourceMessenger::timerCallback()
    {
        if (!connected) { return; }

        // Send all changed parameters, several per packet.
        const auto changed{positions.takeChanged()};
        for (size_t first{0}; first < changed.size(); first += MaxMessagesPerBundle) {
            const auto last{std::min(first + MaxMessagesPerBundle, changed.size())};

            juce::OSCBundle bundle;
            for (auto i{first}; i < last; ++i) {
                bundle.addElement(juce::OSCMessage{changed[i].first, changed[i].second});
            }

            if (!send(bundle)) {
                // Try again at the next tick.
                for (auto i{first}; i < last; ++i) positions.markChanged(changed[i].first);
            }
        }
    }
} // ananas::WFS
