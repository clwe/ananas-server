#ifndef ANANASPTPTIMEBASE_H
#define ANANASPTPTIMEBASE_H

#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>

namespace ananas::Server
{
    /**
     * Keeps track of PTP time, from the Sync and Follow_Up messages of a
     * two-step master and the local times at which they arrive.
     *
     * A Follow_Up carries the time at which its Sync was sent; it may itself
     * arrive late (the switch sends some 10 ms late). So PTP time is tied to
     * the Sync's arrival, or to the Follow_Up's if no Syncs are received.
     *
     * A message that's late for any reason, e.g. because this thread was held
     * up, makes PTP time look too early. Single outliers are ignored: between
     * messages, PTP time continues with the local clock.
     *
     * Not thread-safe.
     */
    class PtpTimebase
    {
    public:
        struct Timestamp
        {
            int64_t ptpTimeNs{0};
            // Local (steady clock) time that corresponds to it; 0 if there's
            // none yet.
            int64_t localTimeNs{0};

            [[nodiscard]] int64_t predict(const int64_t atLocalTimeNs) const
            {
                return ptpTimeNs + (atLocalTimeNs - localTimeNs);
            }
        };

        struct Result
        {
            enum class Type
            {
                // Not for the time base, e.g. an Announce, or a Sync (which
                // has to wait for its Follow_Up).
                nothing,
                // The time base was updated; with newTimebase, it jumped (or
                // is the first).
                accepted,
                newTimebase,
                // An outlier, or an invalid message.
                ignored,
            };

            Type type{Type::nothing};
            // How far the message was off; negative if it was late.
            int64_t errorNs{0};
            // For ignored messages that aren't outliers.
            const char *reason{nullptr};
            // The message's time and when its Sync arrived, if it has one that
            // counts; localTimeNs is 0 otherwise.
            Timestamp timestamp{};
            // It has a time that's impossible.
            bool isTimeInvalid{false};
        };

        // A message from the event port (Sync).
        void handleEvent(const uint8_t *data, int size, int64_t localTimeNs);

        // A message from the general port (Follow_Up, and others).
        Result handleGeneral(const uint8_t *data, int size, int64_t localTimeNs);

        [[nodiscard]] const Timestamp &get() const { return current; }

    private:
        struct Sync
        {
            std::array<uint8_t, 10> sourcePort{};
            uint8_t domain{0};
            uint16_t sequenceId{0};
            int64_t localTimeNs{0};
        };

        static Sync readIdentity(const uint8_t *data, int64_t localTimeNs);

        Result handleTimestamp(const Timestamp &timestamp);

        // The last few Syncs, as a ring.
        std::array<Sync, 8> syncs{};
        size_t nextSync{0};
        int64_t lastSyncTimeNs{0};

        Timestamp current{};
        // The latest message that didn't fit, and how many in a row agreed.
        Timestamp candidate{};
        int candidateCount{0};
    };
}

#endif //ANANASPTPTIMEBASE_H
