#include "SpeakerTest.h"

namespace ananas::WFS
{
    namespace
    {
        // As reported in the announcement.
        constexpr int ReportedSilent = 254;
        constexpr int ReportedNormal = 255;

        int toReported(const int state)
        {
            return state == IdentifyMessage::Normal ? ReportedNormal
                   : state == IdentifyMessage::Silent ? ReportedSilent
                   : state;
        }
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
        if (module->info.identifyProtocol < 1) {
            return "Module " + speaker.moduleIp + " can't play noise: its firmware is too old.";
        }

        return {};
    }

    std::vector<IdentifyMessage> IdentifySender::getMessages(const std::vector<ModuleList::Entry> &modules,
                                                             const Speaker *speaker, const BassManagement &bassManagement,
                                                             const juce::uint32 nowMs)
    {
        std::vector<IdentifyMessage> messages;

        for (const auto &module: modules) {
            if (!module.isConnected || module.info.identifyProtocol < 1) {
                sent.erase(module.ip);
                continue;
            }

            IdentifyMessage message;
            message.moduleIp = module.ip;
            if (speaker != nullptr) {
                message.state = speaker->moduleIp == module.ip ? speaker->output : IdentifyMessage::Silent;
                message.lowpassHz = speaker->role == SpeakerRole::subwoofer ? bassManagement.crossoverHz : 0.f;
            }

            const auto last = sent.find(module.ip);
            const auto isReported = module.info.identifyState == toReported(message.state);
            // Nothing to tell a module that was never in a test.
            if (last == sent.end() && message.state == IdentifyMessage::Normal && isReported) continue;

            const auto isNew = last == sent.end() || last->second.state != message.state
                               || !juce::exactlyEqual(last->second.lowpassHz, message.lowpassHz);
            const auto interval = !isReported ? ResendIntervalMs
                                  : message.state != IdentifyMessage::Normal ? RefreshIntervalMs
                                  : std::numeric_limits<juce::uint32>::max();
            if (!isNew && nowMs - last->second.timeMs < interval) continue;

            sent[module.ip] = {message.state, message.lowpassHz, nowMs};
            messages.push_back(std::move(message));
        }

        return messages;
    }

    bool isIdentifying(const Speaker &speaker, const std::vector<ModuleList::Entry> &modules)
    {
        return std::any_of(modules.begin(), modules.end(), [&speaker](const ModuleList::Entry &m)
        {
            return m.ip == speaker.moduleIp && m.isConnected && m.info.identifyProtocol >= 1
                   && m.info.identifyState == speaker.output;
        });
    }
}
