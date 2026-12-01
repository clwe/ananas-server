#include "RenderLayout.h"
#include "WFSUtils.h"

namespace ananas::WFS
{
    float getMaxPositionMetres(const ModuleInfo &info)
    {
        return info.speakerProtocol >= 1 ? Constants::MaxPositionMetres : Constants::LegacyMaxPositionMetres;
    }

    bool supportsSubwoofers(const ModuleInfo &info)
    {
        return info.firmwareType == ::ananas::Utils::FirmwareType::ambisonicsModule && info.speakerProtocol >= 2;
    }

    bool usesSubFeed(const ModuleInfo &info)
    {
        return info.firmwareType == ::ananas::Utils::FirmwareType::ambisonicsModule && info.speakerProtocol >= 3;
    }

    RenderLayout RenderLayout::compute(const SpeakerLayout& speakerLayout, const std::vector<ModuleList::Entry> &modules,
                                       const BassManagement &bassManagement)
    {
        RenderLayout layout;

        std::map<juce::String, const ModuleList::Entry*> modulesByIp;
        // Unassigned modules sit at the origin.
        for (const auto &m: modules) {
            layout.moduleOutputs[m.ip] = std::vector<OutputGeometry>(static_cast<size_t>(m.info.numSpeakers));
            modulesByIp[m.ip] = &m;
        }

        layout.numRenderedSources = static_cast<int>(Constants::NumSources);

        // Ambisonics speakers by role, whether or not their module is connected,
        // so the gains stay put when one drops out.
        auto numMains = 0, numSubs = 0;
        // Whether any sub really plays the bass; otherwise the mains keep it.
        auto hasActiveSub = false;
        // Whether any of them plays the server's sub feed.
        auto needsSubFeed = false;

        for (const auto &s: speakerLayout.getSpeakers()) {
            if (s.moduleIp.isEmpty()) continue; // no module drives it

            const auto it = layout.moduleOutputs.find(s.moduleIp);
            if (it == layout.moduleOutputs.end()) continue; // module not in the list

            auto &outputs = it->second; // one entry per module output
            const auto numOutputs = static_cast<int>(outputs.size());
            if (s.output < 0 || s.output >= numOutputs) continue;

            outputs[static_cast<size_t>(s.output)] = {
                s.position, s.z - speakerLayout.getListenerHeight(), s.facing, true, 1.f, s.role
            };
            const auto &module = *modulesByIp[s.moduleIp];
            layout.assignedModuleTypes[s.moduleIp] = module.info.firmwareType;

            if (module.info.firmwareType == ananas::Utils::FirmwareType::ambisonicsModule) {
                ++(s.role == SpeakerRole::subwoofer ? numSubs : numMains);
            }
            if (s.role == SpeakerRole::subwoofer && module.isConnected && supportsSubwoofers(module.info)) {
                hasActiveSub = true;
                needsSubFeed = needsSubFeed || usesSubFeed(module.info);
            }
        }

        for (const auto &m: modules) {
            const auto isManaged = hasActiveSub
                                   && m.info.firmwareType == ananas::Utils::FirmwareType::ambisonicsModule;

            for (auto &o: layout.moduleOutputs[m.ip]) {
                // A sub the module can't play as one is a full-range speaker.
                if (!supportsSubwoofers(m.info)) o.role = SpeakerRole::fullRange;
                if (!hasActiveSub) o.role = SpeakerRole::fullRange;
                if (!o.isUsed || !isManaged) continue;

                const auto isSub = o.role == SpeakerRole::subwoofer;
                o.gain = isSub ? bassManagement.getSubGain(numMains, numSubs) : bassManagement.getMainGain();
                if (usesSubFeed(m.info)) continue; // filtered by the server
                o.crossoverHz = isSub || bassManagement.highpassMains ? bassManagement.crossoverHz : 0.f;
            }
        }

        if (needsSubFeed) {
            // Older modules would lose the bass: they get the same channels,
            // without the sub feed.
            const auto allUseSubFeed = std::all_of(modules.begin(), modules.end(), [](const ModuleList::Entry &m)
            {
                return !m.isConnected || usesSubFeed(m.info)
                       || m.info.firmwareType != ::ananas::Utils::FirmwareType::ambisonicsModule;
            });
            layout.bassFilter = {true, bassManagement.filterModel, bassManagement.crossoverHz,
                                 bassManagement.highpassMains && allUseSubFeed};
        }

        // check the maximum possible number of sources that can be rendered for WFS
        for (const auto &m: modules) {
            // don't account for modules that are not assigned to any speaker
            if (layout.assignedModuleTypes.count(m.ip) == 0) continue;
            // Only WFS modules render the sources individually; for an
            // Ambisonics module, numSources counts Ambisonic channels.
            if (m.info.firmwareType == ananas::Utils::FirmwareType::wfsModule) {
                if (m.info.numSources < static_cast<int>(Constants::NumSources)) {
                    ++layout.numLimitingModules;
                }
                layout.numRenderedSources = juce::jmin(layout.numRenderedSources, m.info.numSources);
                layout.maxWfsPositionMetres = juce::jmin(layout.maxWfsPositionMetres, getMaxPositionMetres(m.info));
            }
        }
        return layout;
    }

    std::vector<OutputGeometry> RenderLayout::getSpeakers(const ::ananas::Utils::FirmwareType firmwareType) const
    {
        std::vector<OutputGeometry> speakers;

        for (const auto &[ip, type]: assignedModuleTypes) {
            if (type != firmwareType) continue;
            for (const auto &output: moduleOutputs.at(ip)) {
                if (output.isUsed) speakers.push_back(output);
            }
        }

        return speakers;
    }

    std::vector<juce::Point<float>> RenderLayout::getPositions(const std::vector<OutputGeometry> &outputs)
    {
        std::vector<juce::Point<float>> positions;
        positions.reserve(outputs.size());
        for (const auto &output: outputs) {
            positions.push_back(output.position);
        }
        return positions;
    }

    juce::var RenderLayout::toVar() const
    {
        const auto object{new juce::DynamicObject()};

        object->setProperty(Identifiers::SourceAreaXFromPropertyID, sourceArea.xFrom);
        object->setProperty(Identifiers::SourceAreaXToPropertyID, sourceArea.xTo);
        object->setProperty(Identifiers::SourceAreaYFromPropertyID, sourceArea.yFrom);
        object->setProperty(Identifiers::SourceAreaYToPropertyID, sourceArea.yTo);
        object->setProperty(Identifiers::ArrayNumRenderedSourcesPropertyID, numRenderedSources);
        object->setProperty(Identifiers::ArrayNumLimitingModulesPropertyID, numLimitingModules);
        object->setProperty(Identifiers::ArrayMaxWfsPositionPropertyID, maxWfsPositionMetres);

        return object;
    }
}
