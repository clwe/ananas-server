#include "SecondarySourceMessenger.h"
#include <AnanasUtils.h>

#include "WFSUtils.h"

namespace ananas::WFS
{
    SecondarySourceMessenger::SecondarySourceMessenger()
    {
        if (!socket.bindToPort(Sockets::SecondarySourceMessengerLocalPort, ananas::Utils::Strings::LocalInterfaceIP)) {
            std::cerr << "Secondary Source Messenger failed to bind to port: " << std::strerror(errno) << std::endl;
        }
    }

    bool SecondarySourceMessenger::sendPositions(const juce::String &moduleIP, const std::vector<juce::Point<float>> &positions)
    {
        // For 16 speakers this is about 780 bytes; module firmware from before
        // the receive buffer fix (rxBuffer[128]) crashes on bundles this size.
        juce::OSCBundle bundle;

        for (size_t j{0}; j < positions.size(); ++j) {
            const auto index{static_cast<uint>(j)};
            bundle.addElement(juce::OSCMessage{Params::getSecondarySourcePositionParamID(index, SourcePositionAxis::X), positions[j].x});
            bundle.addElement(juce::OSCMessage{Params::getSecondarySourcePositionParamID(index, SourcePositionAxis::Y), positions[j].y});
        }

        if (!sendBundle(moduleIP, bundle)) return false;

        std::cout << "Sent " << positions.size() << " speaker positions to " << moduleIP << std::endl;
        return true;
    }

    bool SecondarySourceMessenger::sendGeometry(const juce::String &moduleIP, const juce::uint32 setId,
                                                const std::vector<OutputGeometry> &outputs, const int protocol)
    {
        jassert(setId != 0); // 0 means "nothing received" to the module

        // About 1000 bytes for 16 outputs on protocol 2: one datagram.
        juce::OSCBundle bundle;

        // OSC has no unsigned int; the module reads the same 32 bits back
        // as uint32.
        juce::OSCMessage id{"/ss/id"};
        id.addInt32(static_cast<juce::int32>(setId));
        bundle.addElement(id);

        for (size_t j{0}; j < outputs.size(); ++j) {
            const auto &o{outputs[j]};
            juce::OSCMessage output{"/ss/" + juce::String{j}};
            output.addFloat32(o.position.x);
            output.addFloat32(o.position.y);
            output.addFloat32(o.z);
            output.addFloat32(o.facing.x);
            output.addFloat32(o.facing.y);
            output.addFloat32(o.facing.z);
            output.addFloat32(o.isUsed ? o.gain : 0.f);
            if (protocol >= 2) {
                output.addFloat32(o.role == SpeakerRole::subwoofer ? 1.f : 0.f);
                output.addFloat32(o.crossoverHz);
            }
            bundle.addElement(output);
        }

        if (!sendBundle(moduleIP, bundle)) return false;

        std::cout << "Sent " << outputs.size() << " speaker positions (set " << setId << ") to " << moduleIP << std::endl;
        return true;
    }

    bool SecondarySourceMessenger::sendVolume(const juce::String &moduleIP, const float dB)
    {
        juce::OSCBundle bundle;
        bundle.addElement(juce::OSCMessage{"/volume", dB});
        return sendBundle(moduleIP, bundle);
    }

    bool SecondarySourceMessenger::sendIdentify(const IdentifyMessage &message)
    {
        juce::OSCMessage identify{"/identify"};
        identify.addInt32(message.state);
        identify.addFloat32(message.levelDb);
        identify.addFloat32(message.lowpassHz);
        juce::OSCBundle bundle;
        bundle.addElement(identify);
        return sendBundle(message.moduleIp, bundle);
    }

    bool SecondarySourceMessenger::sendBundle(const juce::String &moduleIP, const juce::OSCBundle &bundle)
    {
        // The interface may not have been there at the start.
        if (socket.getBoundPort() < 0) {
            socket.bindToPort(Sockets::SecondarySourceMessengerLocalPort, ananas::Utils::Strings::LocalInterfaceIP);
        }

        disconnect();
        if (!connectToSocket(socket, moduleIP, Sockets::SecondarySourceMessengerRemotePort)) {
            std::cerr << "Failed to connect to socket using address " << moduleIP <<
                    ":" << Sockets::SecondarySourceMessengerRemotePort << std::endl;
            return false;
        }

        if (!send(bundle)) {
            // E.g. no route to the module; its address must be on the same
            // subnet as the local interface.
            std::cerr << "Failed to send to " << moduleIP << ": " << std::strerror(errno) << std::endl;
            return false;
        }

        return true;
    }
}
