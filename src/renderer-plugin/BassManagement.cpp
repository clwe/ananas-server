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

        constexpr float MinLevelDb = -40.f;
        constexpr float MaxSubLevelDb = 12.f;

        float limit(const float value, const float min, const float max, const float fallback)
        {
            return std::isfinite(value) ? juce::jlimit(min, max, value) : fallback;
        }
    }

    float BassManagement::getSubGain(const int numMains, const int numSubs) const
    {
        const auto share = numMains > 0 && numSubs > 0
                               ? static_cast<float>(numMains) / static_cast<float>(numSubs)
                               : 1.f;
        return juce::jmin(MaxOutputGain, share * juce::Decibels::decibelsToGain(subLevelDb) * getMainGain());
    }

    float BassManagement::getMainGain() const
    {
        return juce::Decibels::decibelsToGain(masterLevelDb);
    }

    bool operator==(const BassManagement &a, const BassManagement &b)
    {
        return juce::exactlyEqual(a.crossoverHz, b.crossoverHz) && a.highpassMains == b.highpassMains
               && juce::exactlyEqual(a.subLevelDb, b.subLevelDb) && juce::exactlyEqual(a.masterLevelDb, b.masterLevelDb);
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
        set(s);
    }
}
