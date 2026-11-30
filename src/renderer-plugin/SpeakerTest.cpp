#include "SpeakerTest.h"

namespace ananas::WFS
{
    bool shareStream(const ::ananas::Utils::FirmwareType a, const ::ananas::Utils::FirmwareType b)
    {
        const auto ambisonics = ::ananas::Utils::FirmwareType::ambisonicsModule;
        return (a == ambisonics) == (b == ambisonics);
    }

    juce::String findSpeakerTestProblem(const Speaker &speaker, const std::vector<ModuleList::Entry> &modules)
    {
        if (speaker.moduleIp.isEmpty()) return "No module is assigned to this speaker.";

        const auto module = std::find_if(modules.begin(), modules.end(),
                                         [&](const auto &m) { return m.ip == speaker.moduleIp; });
        if (module == modules.end() || !module->isConnected) {
            return "Module " + speaker.moduleIp + " is not connected.";
        }
        if (speaker.output < 0 || speaker.output >= module->info.numSpeakers) {
            return "Module " + speaker.moduleIp + " doesn't have output " + juce::String{speaker.output} + ".";
        }

        // Modules without mute would play the noise on all their outputs.
        juce::StringArray cannotMute;
        for (const auto &m: modules) {
            if (m.isConnected && m.info.speakerProtocol < 1
                && shareStream(m.info.firmwareType, module->info.firmwareType)) {
                cannotMute.add(m.ip);
            }
        }
        if (!cannotMute.isEmpty()) {
            return "These modules play the same stream and can't mute single outputs (their firmware is too old), "
                   "so they would play the noise too: " + cannotMute.joinIntoString(", ")
                   + ". Update or disconnect them first.";
        }

        return {};
    }

    void applySpeakerTest(std::map<juce::String, std::vector<OutputGeometry>> &moduleOutputs,
                          const juce::String &moduleIp, const int output,
                          const ::ananas::Utils::FirmwareType type, const juce::Point<float> firstSource)
    {
        for (auto &[ip, outputs]: moduleOutputs) {
            for (size_t j = 0; j < outputs.size(); ++j) {
                auto &o = outputs[j];
                o.isUsed = ip == moduleIp && static_cast<int>(j) == output;

                if (o.isUsed && type != ::ananas::Utils::FirmwareType::ambisonicsModule) {
                    // Facing -y, a virtual source (y > 0) has to be behind the
                    // speaker, and a focused one in front of it. Towards y = 0,
                    // so it stays within the module's range.
                    o.position = {firstSource.x, firstSource.y + (firstSource.y > 0.f ? -1.f : 1.f)};
                    o.facing = Direction{};
                }
            }
        }
    }
}
