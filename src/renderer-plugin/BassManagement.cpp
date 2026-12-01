#include "BassManagement.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include "WFSUtils.h"

namespace ananas::WFS
{
    namespace
    {
        // The modules' ranges (faust/ambisonics.dsp).
        constexpr float MinCrossoverHz = 20.f;
        constexpr float MaxCrossoverHz = 500.f;
        constexpr float MaxOutputGain = 16.f;

        // Linear phase: half the length of the FIR, times the crossover (7 ms at
        // 100 Hz).
        constexpr double LinearPhasePeriods = .7;

        constexpr float MinLevelDb = -40.f;
        constexpr float MaxSubLevelDb = 12.f;

        float limit(const float value, const float min, const float max, const float fallback)
        {
            return std::isfinite(value) ? juce::jlimit(min, max, value) : fallback;
        }
    }

    juce::String toString(const BassFilterModel model)
    {
        switch (model) {
            case BassFilterModel::linearPhase: return "linearPhase";
            case BassFilterModel::linkwitzRiley2: return "linkwitzRiley2";
            case BassFilterModel::linkwitzRiley4: break;
        }
        return "linkwitzRiley4";
    }

    BassFilterModel bassFilterModelFromString(const juce::String &s)
    {
        for (const auto model: {BassFilterModel::linearPhase, BassFilterModel::linkwitzRiley2}) {
            if (toString(model) == s) return model;
        }
        return BassFilterModel::linkwitzRiley4;
    }

    double BassFilterSettings::getLatencySeconds() const
    {
        return isActive && model == BassFilterModel::linearPhase ? LinearPhasePeriods / crossoverHz : 0.;
    }

    bool operator==(const BassFilterSettings &a, const BassFilterSettings &b)
    {
        return a.isActive == b.isActive && a.model == b.model
               && juce::exactlyEqual(a.crossoverHz, b.crossoverHz) && a.highpass == b.highpass;
    }

    float BassManagement::getSubGain(const int numMains, const int numSubs) const
    {
        const auto share = numMains > 0 && numSubs > 0
                               ? getDecoderGainOfW(Constants::AmbisonicOrder)
                                 * static_cast<float>(numMains) / static_cast<float>(numSubs)
                               : 1.f;
        return juce::jmin(MaxOutputGain, share * juce::Decibels::decibelsToGain(subLevelDb) * getMainGain());
    }

    float BassManagement::getDecoderGainOfW(const int order)
    {
        const auto x = std::cos(juce::degreesToRadians(137.9 / (order + 1.51)));
        // Sum of (2l + 1) P_l(x); P_0 = 1, so the weight of degree 0 is 1 / sum.
        auto previous = 1., current = x, sum = 1.;
        for (int l = 1; l <= order; ++l) {
            sum += (2 * l + 1) * current;
            const auto next = ((2 * l + 1) * x * current - l * previous) / (l + 1);
            previous = current;
            current = next;
        }
        return static_cast<float>(1. / sum);
    }

    float BassManagement::getMainGain() const
    {
        return juce::Decibels::decibelsToGain(masterLevelDb);
    }

    bool operator==(const BassManagement &a, const BassManagement &b)
    {
        return juce::exactlyEqual(a.crossoverHz, b.crossoverHz) && a.highpassMains == b.highpassMains
               && juce::exactlyEqual(a.subLevelDb, b.subLevelDb) && juce::exactlyEqual(a.masterLevelDb, b.masterLevelDb)
               && a.filterModel == b.filterModel;
    }

    bool operator!=(const BassManagement &a, const BassManagement &b)
    {
        return !(a == b);
    }

    const BassManagement &BassManagementSetup::get() const
    {
        return settings;
    }

    void BassManagementSetup::set(BassManagement newSettings)
    {
        newSettings.crossoverHz = limit(newSettings.crossoverHz, MinCrossoverHz, MaxCrossoverHz, settings.crossoverHz);
        newSettings.subLevelDb = limit(newSettings.subLevelDb, MinLevelDb, MaxSubLevelDb, settings.subLevelDb);
        newSettings.masterLevelDb = limit(newSettings.masterLevelDb, MinLevelDb, 0.f, settings.masterLevelDb);

        if (newSettings == settings) return;

        settings = newSettings;
        sendChangeMessage();
    }

    juce::ValueTree BassManagementSetup::toValueTree() const
    {
        juce::ValueTree tree(Identifiers::BassManagementTreeType);
        tree.setProperty(Identifiers::BassCrossoverPropertyID, settings.crossoverHz, nullptr);
        tree.setProperty(Identifiers::BassHighpassMainsPropertyID, settings.highpassMains, nullptr);
        tree.setProperty(Identifiers::BassSubLevelPropertyID, settings.subLevelDb, nullptr);
        tree.setProperty(Identifiers::BassMasterLevelPropertyID, settings.masterLevelDb, nullptr);
        tree.setProperty(Identifiers::BassFilterModelPropertyID, toString(settings.filterModel), nullptr);
        return tree;
    }

    void BassManagementSetup::fromValueTree(const juce::ValueTree &tree)
    {
        if (!tree.hasType(Identifiers::BassManagementTreeType)) return;

        BassManagement s;
        s.crossoverHz = tree.getProperty(Identifiers::BassCrossoverPropertyID, s.crossoverHz);
        s.highpassMains = tree.getProperty(Identifiers::BassHighpassMainsPropertyID, s.highpassMains);
        s.subLevelDb = tree.getProperty(Identifiers::BassSubLevelPropertyID, s.subLevelDb);
        s.masterLevelDb = tree.getProperty(Identifiers::BassMasterLevelPropertyID, s.masterLevelDb);
        s.filterModel = bassFilterModelFromString(tree[Identifiers::BassFilterModelPropertyID].toString());
        set(s);
    }
}
