#ifndef SWITCHINFO_H
#define SWITCHINFO_H

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>
#include <optional>

namespace ananas
{
    /**
     * What a switch's PTP monitor says.
     */
    struct SwitchPtpStatus
    {
        // For the user.
        juce::String text;
        // Whether it follows a time authority, and has settled.
        bool isOk{false};
        // In ns per second, and ns; only while it follows another clock.
        std::optional<juce::int64> freqDrift, offset;

        // Beyond these, the switch hasn't settled (or sends wrong times).
        static constexpr juce::int64 MaxFreqDrift{100'000};
        static constexpr juce::int64 MaxOffsetNs{100'000};

        /**
         * @param response Parsed JSON; void if there was no response.
         */
        static SwitchPtpStatus fromResponse(const juce::var &response);
    };

    class SwitchInfo
    {
    public:
        [[nodiscard]] juce::ValueTree toValueTree(bool includeStatus = false) const;

        static SwitchInfo fromValueTree(const juce::ValueTree& tree);

        juce::String ip;
        juce::String username;
        juce::String password;
        bool shouldResetPtp{false};
        juce::String lastError;
        SwitchPtpStatus ptpStatus;
    };

    class SwitchList final : public juce::ChangeBroadcaster
    {
    public:
        // What the switch inspector needs to query a switch.
        struct Entry
        {
            juce::Identifier id;
            juce::String ip;
            juce::String username;
            juce::String password;
        };

        void setSwitch(const juce::String& id, const juce::String& ip, const juce::String& username, const juce::String& password);

        void removeSwitch(const juce::String& id);

        void requestPtpReset(const juce::String& id);

        /**
         * Requests a PTP reset for the switch with this address. Returns
         * whether there's one, with a login.
         */
        bool requestPtpResetByAddress(const juce::String &ip);

        /**
         * Returns whether a PTP reset was requested for a switch, and clears
         * the request.
         */
        [[nodiscard]] bool takePtpResetRequest(const juce::Identifier &id);

        void handleResponse(const juce::Identifier &switchID, const juce::var &response);

        [[nodiscard]] std::vector<Entry> getEntries() const;

        [[nodiscard]] juce::ValueTree toValueTree(bool includeStatus = false) const;

        void fromValueTree(const juce::ValueTree& tree);

    private:
        // Accessed from the message thread (UI edits, state save/restore) and
        // the switch inspector thread.
        mutable juce::CriticalSection lock;
        std::map<juce::Identifier, SwitchInfo> switches;
    };
}


#endif //SWITCHINFO_H
