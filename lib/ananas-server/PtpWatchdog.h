#ifndef ANANASPTPWATCHDOG_H
#define ANANASPTPWATCHDOG_H

#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>
#include <optional>

namespace ananas::Server
{
    /**
     * Notices when a switch sends random PTP times, which it does until PTP is
     * reset on it (seen after the time authority's time had jumped back). Then
     * no message agrees with any other. A time that really changes agrees with
     * itself from the second message on, and right messages with one another,
     * whatever is in between.
     *
     * Resetting interrupts the audio for some seconds, so only if it's beyond
     * doubt, not too often, and not for ever if it doesn't help.
     */
    class PtpWatchdog
    {
    public:
        // Messages come once a second.
        static constexpr int NumContradicting{10};
        static constexpr int NumConsistent{30};
        static constexpr int64_t ToleranceNs{100'000'000};
        // For the switch to start again, and to settle.
        static constexpr int64_t MinIntervalNs{60'000'000'000};
        static constexpr int MaxResets{3};

        /**
         * @param ptpTimeNs The time in a message; nothing if it's impossible.
         * @param localTimeNs When it arrived.
         * @return Whether PTP should be reset on the switch now.
         */
        bool update(const std::optional<int64_t> ptpTimeNs, const int64_t localTimeNs)
        {
            const auto isConsistent{
                ptpTimeNs && std::any_of(recent.begin(), recent.end(), [&](const std::optional<Message> &m)
                {
                    return m && std::abs((*ptpTimeNs - m->ptpTimeNs) - (localTimeNs - m->localTimeNs)) <= ToleranceNs;
                })
            };

            recent[next] = ptpTimeNs ? std::optional{Message{*ptpTimeNs, localTimeNs}} : std::nullopt;
            next = (next + 1) % recent.size();

            if (isConsistent) {
                numContradicting = 0;
                // It's fine again; as if nothing had happened.
                if (++numConsistent >= NumConsistent) numResets = 0;
                return false;
            }

            numConsistent = 0;
            if (++numContradicting < NumContradicting || numResets >= MaxResets) return false;
            if (lastResetTimeNs && localTimeNs - *lastResetTimeNs < MinIntervalNs) return false;

            lastResetTimeNs = localTimeNs;
            ++numResets;
            numContradicting = 0;
            return true;
        }

        // How often it has been reset without the times becoming right.
        [[nodiscard]] int getNumResets() const { return numResets; }

    private:
        struct Message
        {
            int64_t ptpTimeNs;
            int64_t localTimeNs;
        };

        // The messages before, as a ring.
        std::array<std::optional<Message>, NumContradicting - 1> recent{};
        size_t next{0};
        int numContradicting{0}, numConsistent{0}, numResets{0};
        std::optional<int64_t> lastResetTimeNs;
    };
}

#endif //ANANASPTPWATCHDOG_H
