#include "CustomLayout.h"
#include "WFSUtils.h"
#include "Volume.h"

namespace ananas::WFS
{
    namespace
    {
        // The rules every speaker of a custom layout follows.
        Speaker normalise(Speaker s)
        {
            if (!std::isfinite(s.position.x)) s.position.x = 0.f;
            if (!std::isfinite(s.position.y)) s.position.y = 0.f;
            if (!std::isfinite(s.z)) s.z = 0.f;
            s.facing = s.facing.normalised();
            if (s.moduleIp.isEmpty()) s.output = -1;
            return s;
        }
    }

    juce::String toString(const LayoutMode mode)
    {
        return mode == LayoutMode::custom ? "custom" : "linearArray";
    }

    LayoutMode layoutModeFromString(const juce::String &s)
    {
        return s == "custom" ? LayoutMode::custom : LayoutMode::linearArray;
    }

    const SpeakerLayout &CustomLayout::getLayout() const
    {
        return layout;
    }

    void CustomLayout::setSpeakers(std::vector<Speaker> speakers)
    {
        apply(std::move(speakers));
    }

    void CustomLayout::setMaxVolumeDb(const float dB)
    {
        if (!std::isfinite(dB)) return;

        const auto limited = juce::jlimit(Volume::MutedDb, Volume::MaxDb, dB);
        if (juce::exactlyEqual(limited, layout.getMaxVolumeDb())) return;

        layout.setMaxVolumeDb(limited);
        sendChangeMessage();
    }

    void CustomLayout::setListenerHeight(const float metres)
    {
        if (!std::isfinite(metres)) return;

        const auto limited = juce::jlimit(-Constants::MaxPositionMetres, Constants::MaxPositionMetres, metres);
        if (juce::exactlyEqual(limited, layout.getListenerHeight())) return;

        layout.setListenerHeight(limited);
        sendChangeMessage();
    }

    int CustomLayout::addSpeaker(const Speaker &speaker)
    {
        auto speakers = layout.getSpeakers();
        speakers.push_back(speaker);
        apply(std::move(speakers));
        return static_cast<int>(layout.getSpeakers().size()) - 1;
    }

    void CustomLayout::removeSpeaker(const int index)
    {
        if (!isValidIndex(index)) return;

        auto speakers = layout.getSpeakers();
        speakers.erase(speakers.begin() + index);
        apply(std::move(speakers));
    }

    void CustomLayout::setPosition(const int index, const juce::Point<float> position)
    {
        if (!isValidIndex(index)) return;

        auto speakers = layout.getSpeakers();
        speakers[static_cast<size_t>(index)].position = position;
        apply(std::move(speakers));
    }

    void CustomLayout::setHeight(const int index, const float z)
    {
        if (!isValidIndex(index)) return;

        auto speakers = layout.getSpeakers();
        speakers[static_cast<size_t>(index)].z = z;
        apply(std::move(speakers));
    }

    void CustomLayout::setFacing(const int index, const Direction facing)
    {
        if (!isValidIndex(index)) return;

        auto speakers = layout.getSpeakers();
        speakers[static_cast<size_t>(index)].facing = facing;
        apply(std::move(speakers));
    }

    void CustomLayout::setRole(const int index, const SpeakerRole role)
    {
        if (!isValidIndex(index)) return;

        auto speakers = layout.getSpeakers();
        speakers[static_cast<size_t>(index)].role = role;
        apply(std::move(speakers));
    }

    void CustomLayout::setModule(const int index, const juce::String &moduleIp, const int output)
    {
        if (!isValidIndex(index)) return;

        auto speakers = layout.getSpeakers();
        auto &s = speakers[static_cast<size_t>(index)];
        s.moduleIp = moduleIp;
        s.output = output;
        apply(std::move(speakers));
    }

    int CustomLayout::assignOutputs(const std::vector<int> &indices, const juce::String &moduleIp, const int numOutputs)
    {
        auto speakers = layout.getSpeakers();
        auto numAssigned = 0;

        for (const auto index: indices) {
            if (!isValidIndex(index)) continue;
            if (moduleIp.isNotEmpty() && numAssigned >= numOutputs) break;

            auto &s = speakers[static_cast<size_t>(index)];
            s.moduleIp = moduleIp;
            s.output = moduleIp.isEmpty() ? -1 : numAssigned;
            ++numAssigned;
        }

        apply(std::move(speakers));
        return numAssigned;
    }

    juce::ValueTree CustomLayout::toValueTree() const
    {
        juce::ValueTree tree(Identifiers::CustomLayoutTreeType);
        tree.setProperty(Identifiers::MaxVolumePropertyID, layout.getMaxVolumeDb(), nullptr);
        tree.setProperty(Identifiers::ListenerHeightPropertyID, layout.getListenerHeight(), nullptr);
        const auto &speakers = layout.getSpeakers();

        for (size_t i = 0; i < speakers.size(); ++i) {
            const auto &s = speakers[i];
            juce::ValueTree speaker(Identifiers::SpeakerTreeType);
            speaker.setProperty(Identifiers::SpeakerIndexPropertyID, static_cast<int>(i), nullptr);
            speaker.setProperty(Identifiers::SpeakerXPropertyID, s.position.x, nullptr);
            speaker.setProperty(Identifiers::SpeakerYPropertyID, s.position.y, nullptr);
            speaker.setProperty(Identifiers::SpeakerZPropertyID, s.z, nullptr);
            speaker.setProperty(Identifiers::SpeakerFacingXPropertyID, s.facing.x, nullptr);
            speaker.setProperty(Identifiers::SpeakerFacingYPropertyID, s.facing.y, nullptr);
            speaker.setProperty(Identifiers::SpeakerFacingZPropertyID, s.facing.z, nullptr);
            speaker.setProperty(Identifiers::SpeakerModuleIpPropertyID, s.moduleIp, nullptr);
            speaker.setProperty(Identifiers::SpeakerOutputPropertyID, s.output, nullptr);
            speaker.setProperty(Identifiers::SpeakerRolePropertyID, toString(s.role), nullptr);
            tree.addChild(speaker, -1, nullptr);
        }

        return tree;
    }

    void CustomLayout::fromValueTree(const juce::ValueTree &tree)
    {
        if (!tree.hasType(Identifiers::CustomLayoutTreeType)) return;

        setMaxVolumeDb(tree.getProperty(Identifiers::MaxVolumePropertyID, 0.f));
        setListenerHeight(tree.getProperty(Identifiers::ListenerHeightPropertyID, 0.f));

        // Ordered by their index property, not by their order in the tree.
        std::vector<std::pair<int, Speaker>> indexed;

        for (const auto &child: tree) {
            if (!child.hasType(Identifiers::SpeakerTreeType)) continue;

            Speaker s;
            s.position = {child[Identifiers::SpeakerXPropertyID], child[Identifiers::SpeakerYPropertyID]};
            // Saved before heights and directions existed: z = 0, facing the listener.
            s.z = child.getProperty(Identifiers::SpeakerZPropertyID, 0.f);
            const Direction defaultFacing;
            s.facing = {child.getProperty(Identifiers::SpeakerFacingXPropertyID, defaultFacing.x),
                        child.getProperty(Identifiers::SpeakerFacingYPropertyID, defaultFacing.y),
                        child.getProperty(Identifiers::SpeakerFacingZPropertyID, defaultFacing.z)};
            s.moduleIp = child[Identifiers::SpeakerModuleIpPropertyID].toString();
            s.output = child.getProperty(Identifiers::SpeakerOutputPropertyID, -1);
            s.role = speakerRoleFromString(child[Identifiers::SpeakerRolePropertyID].toString());
            indexed.emplace_back(child.getProperty(Identifiers::SpeakerIndexPropertyID, static_cast<int>(indexed.size())), s);
        }

        std::stable_sort(indexed.begin(), indexed.end(), [](const auto &a, const auto &b) { return a.first < b.first; });

        std::vector<Speaker> speakers;
        speakers.reserve(indexed.size());
        for (auto &[index, s]: indexed) {
            speakers.push_back(std::move(s));
        }

        apply(std::move(speakers));
    }

    void CustomLayout::apply(std::vector<Speaker> speakers)
    {
        for (auto &s: speakers) {
            s = normalise(std::move(s));
        }

        if (speakers == layout.getSpeakers()) return;

        layout.setSpeakers(std::move(speakers));
        sendChangeMessage();
    }

    bool CustomLayout::isValidIndex(const int index) const
    {
        return index >= 0 && index < static_cast<int>(layout.getSpeakers().size());
    }
}
