#ifndef VIRTUALSOURCEMESSENGER_H
#define VIRTUALSOURCEMESSENGER_H

#include <AnanasUtils.h>
#include <ErrorReporter.h>
#include <Server.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_osc/juce_osc.h>
#include "SourceArea.h"
#include "ChangedValues.h"

namespace ananas::WFS
{
    /**
     * Sends source positions to the WFS modules (/vs): all that changed, 30
     * times a second. The thread only connects the socket.
     */
    class VirtualSourceMessenger final : public juce::Thread,
                               public juce::OSCSender,
                               public juce::AudioProcessorValueTreeState::Listener,
                               public juce::Timer
    {
    public:
        VirtualSourceMessenger(const ::ananas::Utils::SenderThreadSocketParams &p, juce::AudioProcessorValueTreeState& apvts);

        ~VirtualSourceMessenger();

        bool connect();

        void run() override;

        void parameterChanged(const juce::String &parameterID, float newValue) override;

        /**
         * Set the source area; normalised virtual source positions are
         * mapped onto it.
         */
        void setSourceArea(const SourceArea &area);

        void timerCallback() override;

    private:
        // Keeps a bundle well within the modules' receive buffer (one MTU),
        // however many sources there are.
        static constexpr size_t MaxMessagesPerBundle{32};

        juce::DatagramSocket socket;
        juce::String ip;
        juce::uint16 localPort, remotePort;
        std::atomic<bool> connected{false};
        // Of the thread.
        ::ananas::ErrorReporter errors;
        ChangedValues positions;
        AtomicSourceArea sourceArea;
        juce::AudioProcessorValueTreeState& state;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VirtualSourceMessenger)
    };
} // ananas::WFS

#endif //VIRTUALSOURCEMESSENGER_H
