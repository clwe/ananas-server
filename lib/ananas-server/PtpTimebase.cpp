#include "PtpTimebase.h"
#include "ServerUtils.h"
#include <algorithm>
#include <cstdlib>

namespace ananas::Server
{
    PtpTimebase::Sync PtpTimebase::readIdentity(const uint8_t *data, const int64_t localTimeNs)
    {
        Sync sync;
        std::copy_n(data + 20, sync.sourcePort.size(), sync.sourcePort.begin());
        sync.domain = data[4];
        sync.sequenceId = static_cast<uint16_t>(data[30] << 8 | data[31]);
        sync.localTimeNs = localTimeNs;
        return sync;
    }

    void PtpTimebase::handleEvent(const uint8_t *data, const int size, const int64_t localTimeNs)
    {
        if (size < Constants::PTPHeaderSize || (data[0] & 0x0f) != Constants::PTPSyncMessageType) return;

        syncs[nextSync] = readIdentity(data, localTimeNs);
        nextSync = (nextSync + 1) % syncs.size();
        lastSyncTimeNs = localTimeNs;
    }

    PtpTimebase::Result PtpTimebase::handleGeneral(const uint8_t *data, const int size, const int64_t localTimeNs)
    {
        if (size < Constants::PTPFollowUpMinSize || (data[0] & 0x0f) != Constants::PTPFollowUpMessageType) return {};

        int64_t seconds{0}, nanoseconds{0};
        for (int i{0}; i < 6; ++i) seconds = seconds << 8 | data[34 + i];
        for (int i{0}; i < 4; ++i) nanoseconds = nanoseconds << 8 | data[40 + i];

        if (seconds >= Constants::PTPMaxSeconds || nanoseconds >= Constants::NSPS) {
            return {Result::Type::ignored, 0, "invalid timestamp", {}, true};
        }

        Timestamp timestamp{seconds * Constants::NSPS + nanoseconds, localTimeNs};

        const auto isRecent{
            [localTimeNs](const int64_t syncTimeNs)
            {
                return syncTimeNs != 0 && localTimeNs - syncTimeNs < Constants::PTPSyncTimeoutNs;
            }
        };
        // Without any Syncs (e.g. if their port can't be opened), the
        // Follow_Up's own arrival has to do.
        if (isRecent(lastSyncTimeNs)) {
            const auto identity{readIdentity(data, localTimeNs)};
            const auto sync{
                std::find_if(syncs.begin(), syncs.end(), [&](const Sync &s)
                {
                    return isRecent(s.localTimeNs) && s.sequenceId == identity.sequenceId
                           && s.domain == identity.domain && s.sourcePort == identity.sourcePort;
                })
            };
            if (sync == syncs.end()) return {Result::Type::ignored, 0, "no matching Sync", {}, false};
            timestamp.localTimeNs = sync->localTimeNs;
            // Each Sync has one Follow_Up.
            sync->localTimeNs = 0;
        }

        auto result{handleTimestamp(timestamp)};
        result.timestamp = timestamp;
        return result;
    }

    PtpTimebase::Result PtpTimebase::handleTimestamp(const Timestamp &timestamp)
    {
        const auto accept{
            [&](const Result::Type type, const int64_t error)
            {
                current = timestamp;
                candidateCount = 0;
                return Result{type, error, nullptr, {}, false};
            }
        };

        const auto hasTimebase{current.localTimeNs != 0};
        const auto errorNs{hasTimebase ? timestamp.ptpTimeNs - current.predict(timestamp.localTimeNs) : 0};

        if (hasTimebase && std::abs(errorNs) <= Constants::PTPOutlierThresholdNs) {
            return accept(Result::Type::accepted, errorNs);
        }

        // An outlier, or PTP time is really different from what we thought:
        // then several messages in a row agree with one another.
        const auto agrees{
            candidateCount > 0
            && std::abs(timestamp.ptpTimeNs - candidate.predict(timestamp.localTimeNs)) <= Constants::PTPOutlierThresholdNs
        };
        candidateCount = agrees ? candidateCount + 1 : 1;
        candidate = timestamp;

        // Far off: the master's time has changed. A little off: too early
        // means that what we thought was based on a late message, so correct
        // it soon; too late may be a busy network, so wait longer.
        const auto isJump{!hasTimebase || std::abs(errorNs) > Constants::PTPTimestampToleranceNs};
        const auto numRequired{
            !hasTimebase || (!isJump && errorNs > 0) ? 2
            : isJump ? Constants::PTPNewTimebaseCount
            : Constants::PTPLateCount
        };
        if (candidateCount >= numRequired) {
            return accept(isJump ? Result::Type::newTimebase : Result::Type::accepted, errorNs);
        }

        // The first is neither good nor bad.
        return {hasTimebase ? Result::Type::ignored : Result::Type::nothing, errorNs, nullptr, {}, false};
    }
}
