#ifndef BASSMANAGEMENT_H
#define BASSMANAGEMENT_H

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

namespace ananas::WFS
{
    /**
     * How Ambisonics modules share the bass between subwoofers and full-range
     * speakers. Only matters for layouts with subwoofers. See teensy-audiosync
     * docs/firmware-handover-subwoofers.md.
     */
    struct BassManagement
    {
        // Lowpass for the subs, and highpass for the full-range speakers.
        float crossoverHz = 100.f;
        bool highpassMains = true;
        // Added to the computed gain of the subs (see getSubGain).
        float subLevelDb = 0.f;
        // Attenuates full-range speakers and subs alike, so the subs' gain
        // doesn't clip their outputs.
        float masterLevelDb = 0.f;

        /**
         * Linear gain of each sub, master level included. The decode isn't
         * normalised by the number of speakers, and the bass of the full-range
         * speakers adds up coherently, so each sub makes up for its share of
         * them. Limited to what the modules accept.
         */
        [[nodiscard]] float getSubGain(int numMains, int numSubs) const;

        [[nodiscard]] float getMainGain() const;
    };

    bool operator==(const BassManagement &a, const BassManagement &b);

    bool operator!=(const BassManagement &a, const BassManagement &b);

    /**
     * The plugin's bass management settings: the one live instance, changed
     * only through set(), which keeps it within the valid ranges and notifies
     * listeners. Saved with the project.
     */
    class BassManagementSetup final : public juce::ChangeBroadcaster
    {
    public:
        BassManagementSetup() = default;

        [[nodiscard]] const BassManagement &get() const;

        void set(BassManagement newSettings);

        [[nodiscard]] juce::ValueTree toValueTree() const;

        // Applies the same rules as set(); missing values keep the defaults.
        void fromValueTree(const juce::ValueTree &tree);

    private:
        BassManagement settings;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BassManagementSetup)
    };
}

#endif //BASSMANAGEMENT_H
