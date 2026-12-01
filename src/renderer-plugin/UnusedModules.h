#ifndef UNUSEDMODULES_H
#define UNUSEDMODULES_H

#include <ClientInfo.h>
#include "LinearArray.h"
#include "SpeakerLayout.h"

namespace ananas::WFS
{
    /**
     * Known modules that nothing needs: not connected, and not assigned in
     * the linear array or the custom layout, whichever is in use.
     */
    inline juce::StringArray findUnusedModules(const std::vector<ModuleList::Entry> &modules,
                                               const LinearArraySettings &linearArray, const SpeakerLayout &customLayout)
    {
        juce::StringArray unused;

        for (const auto &module: modules) {
            const auto &slots = linearArray.slotModuleIps;
            const auto &speakers = customLayout.getSpeakers();
            const auto isAssigned = std::find(slots.begin(), slots.end(), module.ip) != slots.end()
                                    || std::any_of(speakers.begin(), speakers.end(),
                                                   [&module](const Speaker &s) { return s.moduleIp == module.ip; });
            if (!module.isConnected && !isAssigned) unused.add(module.ip);
        }

        return unused;
    }
}

#endif //UNUSEDMODULES_H
