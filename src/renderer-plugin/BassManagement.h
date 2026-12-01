#ifndef BASSMANAGEMENT_H
#define BASSMANAGEMENT_H

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

namespace ananas::WFS
{
    // The lowpass of the sub feed (and the matching highpass) the server
    // computes for modules on speaker protocol 3.
    enum class BassFilterModel
    {
        linkwitzRiley4,
        linkwitzRiley2,
        // Adds latency (see BassFilterSettings); needs no highpass, as it
        // never cancels with unfiltered mains.
        linearPhase,
    };

    // For saving; bassFilterModelFromString returns linkwitzRiley4 for
    // anything unknown.
    juce::String toString(BassFilterModel model);
    BassFilterModel bassFilterModelFromString(const juce::String &s);

    /**
     * What the server's BassFilter does, derived from BassManagement and the
     * connected modules. The default does nothing.
     */
    struct BassFilterSettings
    {
        bool isActive = false;
        BassFilterModel model = BassFilterModel::linkwitzRiley4;
        float crossoverHz = 100.f;
        bool highpass = false;

        // Of the whole signal: 7 ms at 100 Hz for linear phase, inversely
        // proportional to the crossover; otherwise 0.
        [[nodiscard]] double getLatencySeconds() const;
    };

    bool operator==(const BassFilterSettings &a, const BassFilterSettings &b);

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
        BassFilterModel filterModel = BassFilterModel::linkwitzRiley4;

        /**
         * Linear gain of each sub, master level included: what makes the subs
         * together as loud as the full-range speakers' bass. Those get W with
         * getDecoderGainOfW(), and add up coherently. Limited to what the
         * modules accept.
         */
        [[nodiscard]] float getSubGain(int numMains, int numSubs) const;

        [[nodiscard]] float getMainGain() const;

        /**
         * How much of W the modules' decoder feeds each full-range speaker:
         * the max-rE weight of degree 0, normalised so that the weights add up
         * to 1 in the source's direction (wre in the firmware's faust/ylm.lib).
         */
        static float getDecoderGainOfW(int order);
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
