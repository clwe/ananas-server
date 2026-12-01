#include "SwitchInfo.h"
#include <AnanasUtils.h>

namespace ananas
{
    SwitchPtpStatus SwitchPtpStatus::fromResponse(const juce::var &response)
    {
        using Ids = Utils::Identifiers;
        SwitchPtpStatus status;

        if (response.isVoid()) {
            status.text = "No response";
            return status;
        }

        const auto *entries{response.getArray()};
        if (entries == nullptr) {
            // An error: {"error": 401, "message": "Unauthorized", "detail": ...}
            const auto detail{response.getProperty(Ids::SwitchErrorDetailPropertyId, {}).toString()};
            const auto message{response.getProperty(Ids::SwitchErrorMessagePropertyId, {}).toString()};
            status.text = "Error: " + (detail.isNotEmpty() ? detail : message.isNotEmpty() ? message : juce::String{"unknown"});
            return status;
        }

        // Also the response to disabling and enabling PTP.
        if (entries->isEmpty()) {
            status.text = "Waiting for PTP";
            return status;
        }

        const auto &monitor{entries->getReference(0)};

        // E.g. "ports are not running".
        if (const auto about{monitor.getProperty(Ids::SwitchAboutPropertyId, {}).toString()}; about.isNotEmpty()) {
            status.text = "PTP: " + about;
            return status;
        }

        // It also reports a drift and an offset then, which mean nothing.
        if (monitor.getProperty(Ids::SwitchIAmGmPropertyId, {}).toString() == "true"
            || monitor.getProperty(Ids::SwitchIAmGmPropertyId, {}) == juce::var{true}) {
            status.text = "No time authority: the switch is the grandmaster";
            return status;
        }

        const auto read{
            [&monitor](const juce::Identifier &id) -> std::optional<juce::int64>
            {
                if (!monitor.hasProperty(id)) return {};
                return static_cast<juce::int64>(monitor[id]);
            }
        };
        status.freqDrift = read(Ids::SwitchFreqDriftPropertyId);
        status.offset = read(Ids::SwitchOffsetPropertyId);
        if (!status.freqDrift || !status.offset) {
            status.text = "PTP: not synchronised";
            return status;
        }

        const auto gm{monitor.getProperty(Ids::SwitchGmClockIdPropertyId, {}).toString()};
        status.text = gm.isNotEmpty() ? "Following " + gm : juce::String{"Following a time authority"};
        const auto isWithin{[](const juce::int64 v, const juce::int64 limit) { return v <= limit && v >= -limit; }};
        status.isOk = isWithin(*status.freqDrift, MaxFreqDrift) && isWithin(*status.offset, MaxOffsetNs);
        if (!status.isOk) status.text << ", not settled";
        return status;
    }

    juce::ValueTree SwitchInfo::toValueTree(const bool includeStatus) const
    {
        juce::ValueTree tree(Utils::Identifiers::SwitchTreeType);
        tree.setProperty(Utils::Identifiers::SwitchIpPropertyID, ip, nullptr);
        tree.setProperty(Utils::Identifiers::SwitchUsernamePropertyID, username, nullptr);
        tree.setProperty(Utils::Identifiers::SwitchPasswordPropertyID, password, nullptr);
        if (includeStatus) {
            tree.setProperty(Utils::Identifiers::SwitchStatusPropertyId, ptpStatus.text, nullptr);
            tree.setProperty(Utils::Identifiers::SwitchStatusIsOkPropertyId, ptpStatus.isOk, nullptr);
            // Empty, rather than missing, when there's none: the old values
            // would stay otherwise.
            tree.setProperty(Utils::Identifiers::SwitchFreqDriftPropertyId,
                             ptpStatus.freqDrift ? juce::var{*ptpStatus.freqDrift} : juce::var{juce::String{}}, nullptr);
            tree.setProperty(Utils::Identifiers::SwitchOffsetPropertyId,
                             ptpStatus.offset ? juce::var{*ptpStatus.offset} : juce::var{juce::String{}}, nullptr);
        }
        return tree;
    }

    SwitchInfo SwitchInfo::fromValueTree(const juce::ValueTree &tree)
    {
        SwitchInfo info;
        info.ip = tree.getProperty(Utils::Identifiers::SwitchIpPropertyID);
        info.username = tree.getProperty(Utils::Identifiers::SwitchUsernamePropertyID);
        info.password = tree.getProperty(Utils::Identifiers::SwitchPasswordPropertyID);
        return info;
    }

    //==========================================================================
    void SwitchList::setSwitch(const juce::String& id, const juce::String& ip, const juce::String& username, const juce::String& password)
    {
        if (id.isEmpty()) return;

        bool changed{false};
        {
            const juce::ScopedLock sl{lock};

            // Find the switch, or create it.
            auto iter{switches.find(id)};
            if (iter == switches.end()) {
                iter = switches.insert(std::make_pair(juce::Identifier{id}, SwitchInfo{})).first;
                std::cout << "Adding " << id << std::endl;
                changed = true;
            }

            auto &s{iter->second};
            if (ip != s.ip || username != s.username || password != s.password) {
                s.ip = ip;
                s.username = username;
                s.password = password;
                // An error from the old settings no longer applies.
                s.lastError = {};
                s.ptpStatus = {};
                changed = true;
            }
        }

        if (changed) sendChangeMessage();
    }

    void SwitchList::removeSwitch(const juce::String& id)
    {
        if (id.isEmpty()) return;

        bool changed{false};
        {
            const juce::ScopedLock sl{lock};

            // Find the switch and remove it.
            auto iter{switches.find(id)};
            if (iter != switches.end()) {
                switches.erase(iter);
                std::cout << "Removing " << id << std::endl;
                changed = true;
            }
        }

        if (changed) sendChangeMessage();
    }

    void SwitchList::requestPtpReset(const juce::String& id)
    {
        if (id.isEmpty()) return;

        {
            const juce::ScopedLock sl{lock};
            // Find the switch and set ptp reset request
            auto iter{switches.find(id)};
            if (iter != switches.end()) {
                iter->second.shouldResetPtp = true;
                std::cout << "Resetting PTP for " << id << std::endl;
            }
        }
    }

    bool SwitchList::requestPtpResetByAddress(const juce::String &ip)
    {
        const juce::ScopedLock sl{lock};

        for (auto &[id, s]: switches) {
            if (s.ip != ip || s.username.isEmpty() || s.password.isEmpty()) continue;
            s.shouldResetPtp = true;
            return true;
        }
        return false;
    }

    bool SwitchList::takePtpResetRequest(const juce::Identifier &id)
    {
        const juce::ScopedLock sl{lock};
        const auto iter{switches.find(id)};
        if (iter == switches.end()) return false;
        return std::exchange(iter->second.shouldResetPtp, false);
    }

    void SwitchList::handleResponse(const juce::Identifier &switchID, const juce::var &response)
    {
        {
            const juce::ScopedLock sl{lock};

            // The switch may have been removed while the request was in flight.
            const auto iter{switches.find(switchID)};
            if (iter == switches.end()) return;

            iter->second.ptpStatus = SwitchPtpStatus::fromResponse(response);

            if (response.isArray()) {
                iter->second.lastError = {};
            } else {
                // Probably an error response, e.g. incorrect ip/username/password.
                // Log it once rather than on every poll.
                const auto error{response.isVoid() ? juce::String{"no response"} : juce::JSON::toString(response, true)};
                if (error != iter->second.lastError) {
                    std::cerr << "Switch " << iter->second.ip << ": " << error << std::endl;
                    iter->second.lastError = error;
                }
            }
        }

        sendChangeMessage();
    }

    std::vector<SwitchList::Entry> SwitchList::getEntries() const
    {
        const juce::ScopedLock sl{lock};
        std::vector<Entry> entries;
        entries.reserve(switches.size());

        for (const auto &[id, s]: switches) {
            entries.push_back({id, s.ip, s.username, s.password});
        }

        return entries;
    }

    juce::ValueTree SwitchList::toValueTree(const bool includeStatus) const
    {
        const juce::ScopedLock sl{lock};
        juce::ValueTree tree(Utils::Identifiers::SwitchesParamID);

        for (const auto &[identifier, switchInfo]: switches) {
            auto switchTree{switchInfo.toValueTree(includeStatus)};
            switchTree.setProperty(Utils::Identifiers::SwitchIdentifierPropertyID, identifier.toString(), nullptr);
            tree.addChild(switchTree, -1, nullptr);
        }

        return tree;
    }

    void SwitchList::fromValueTree(const juce::ValueTree &tree)
    {
        {
            const juce::ScopedLock sl{lock};

            switches.clear();

            for (int i{0}; i < tree.getNumChildren(); ++i) {
                auto switchTree{tree.getChild(i)};
                if (!switchTree.hasType(Utils::Identifiers::SwitchTreeType)) continue;
                const auto identifier{switchTree.getProperty(Utils::Identifiers::SwitchIdentifierPropertyID).toString()};
                if (identifier.isEmpty()) continue;
                switches[identifier] = SwitchInfo::fromValueTree(switchTree);
            }
        }

        // Let the UI know about the restored switches.
        sendChangeMessage();
    }
}
