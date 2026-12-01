#include <PtpTimebase.h>
#include <Packet.h>
#include <ServerUtils.h>

using ananas::Server::PtpTimebase;
using Type = PtpTimebase::Result::Type;

namespace
{
    constexpr int64_t Ms{1'000'000};
    constexpr int64_t Second{1'000'000'000};
    // Local time minus PTP time, when messages arrive without delay.
    constexpr int64_t Offset{123'456'789'000};

    std::array<uint8_t, 76> makeMessage(const uint8_t type, const uint16_t sequenceId, const int64_t originNs = 0,
                                        const uint8_t port = 7)
    {
        std::array<uint8_t, 76> m{};
        m[0] = type;
        m[1] = 2;
        m[29] = port;
        m[30] = static_cast<uint8_t>(sequenceId >> 8);
        m[31] = static_cast<uint8_t>(sequenceId & 0xff);
        auto seconds = originNs / Second;
        auto nanoseconds = originNs % Second;
        for (size_t i = 0; i < 6; ++i, seconds >>= 8) m[39 - i] = static_cast<uint8_t>(seconds & 0xff);
        for (size_t i = 0; i < 4; ++i, nanoseconds >>= 8) m[43 - i] = static_cast<uint8_t>(nanoseconds & 0xff);
        return m;
    }

    // A switch that sends a Sync and a Follow_Up every second.
    struct Master
    {
        PtpTimebase timebase;
        int64_t ptp = 1000 * Second;
        uint16_t sequenceId = 65530; // wraps soon
        bool sendsSyncs = true;

        PtpTimebase::Result tick(const int64_t syncLate = 0, const int64_t followUpLate = 0)
        {
            ptp += Second;
            ++sequenceId;
            const auto sync = makeMessage(0, sequenceId);
            const auto followUp = makeMessage(8, sequenceId, ptp);
            if (sendsSyncs) timebase.handleEvent(sync.data(), 44, ptp + Offset + syncLate);
            return timebase.handleGeneral(followUp.data(), 76, ptp + Offset + followUpLate);
        }

        // How far the timebase's idea of PTP time is off, now.
        [[nodiscard]] int64_t error() const { return timebase.get().predict(ptp + Offset) - ptp; }

        void start(const int numTicks = 3) { for (int i = 0; i < numTicks; ++i) tick(); }
    };
}

class PtpTimebaseTests final : public juce::UnitTest
{
public:
    PtpTimebaseTests() : UnitTest("PtpTimebase", "Server") {}

    void runTest() override
    {
        beginTest("The first time base needs two messages that agree");
        {
            Master m;
            expect(m.tick() .type == Type::nothing);
            expectEquals(static_cast<int>(m.timebase.get().localTimeNs), 0);
            expect(m.tick().type == Type::newTimebase);
            expect(m.error() == 0);
            for (int i = 0; i < 20; ++i) expect(m.tick().type == Type::accepted);
            expect(m.error() == 0);
        }

        beginTest("A late Follow_Up doesn't matter if its Sync was on time");
        {
            Master m;
            m.start();
            for (const auto late: {10, 90, 400, 900}) {
                expect(m.tick(0, late * Ms).type == Type::accepted);
                expect(m.error() == 0);
            }
        }

        beginTest("A late Sync is ignored");
        {
            Master m;
            m.start();
            const auto result = m.tick(10 * Ms, 11 * Ms);
            expect(result.type == Type::ignored && result.errorNs == -10 * Ms);
            expect(m.error() == 0);
            expect(m.tick().type == Type::accepted);
            // Several, but differently late.
            for (const auto late: {12, 25, 7, 40, 18}) expect(m.tick(late * Ms, late * Ms).type == Type::ignored);
            expect(m.error() == 0);
        }

        beginTest("Constantly late: believed after a while, without re-stamping");
        {
            Master m;
            m.start();
            for (int i = 1; i < ananas::Server::Constants::PTPLateCount; ++i) {
                expect(m.tick(10 * Ms, 10 * Ms).type == Type::ignored);
            }
            expect(m.tick(10 * Ms, 10 * Ms).type == Type::accepted);
            expect(m.error() == -10 * Ms);
            // Back to normal: corrected soon.
            expect(m.tick().type == Type::ignored);
            expect(m.tick().type == Type::accepted);
            expect(m.error() == 0);
        }

        beginTest("The master's time jumps");
        {
            Master m;
            m.start();
            m.timebase.handleEvent(nullptr, 0, 0);
            // PTP time moves on, local time doesn't: an hour ahead.
            const auto before = m.ptp;
            m.ptp += 3600 * Second;
            const auto send = [&]
            {
                m.ptp += Second;
                ++m.sequenceId;
                const auto local = before + Offset + (m.ptp - before - 3600 * Second);
                const auto sync = makeMessage(0, m.sequenceId);
                const auto followUp = makeMessage(8, m.sequenceId, m.ptp);
                m.timebase.handleEvent(sync.data(), 44, local);
                return m.timebase.handleGeneral(followUp.data(), 76, local);
            };
            expect(send().type == Type::ignored);
            expect(send().type == Type::ignored);
            expect(send().type == Type::newTimebase);
            expect(send().type == Type::accepted);
        }

        beginTest("Without Syncs, the Follow_Up's arrival is used; outliers are ignored");
        {
            Master m;
            m.sendsSyncs = false;
            m.start();
            expect(m.tick(0, Ms / 2).type == Type::accepted);
            expect(m.tick(0, 10 * Ms).type == Type::ignored);
            expect(std::abs(m.error()) <= Ms / 2);
            expect(m.tick().type == Type::accepted);

            // Syncs appear, and disappear again.
            m.sendsSyncs = true;
            expect(m.tick(0, 10 * Ms).type == Type::accepted);
            m.sendsSyncs = false;
            for (int i = 0; i < 2; ++i) expect(m.tick().reason != nullptr);
            expect(m.tick().type == Type::accepted);
        }

        beginTest("Follow_Ups of other Syncs, ports and domains don't count");
        {
            Master m;
            m.start();
            const auto local = m.ptp + Offset + Second;
            const auto sync = makeMessage(0, 100);
            m.timebase.handleEvent(sync.data(), 44, local);

            const auto isIgnored = [&](const std::array<uint8_t, 76> &f)
            {
                const auto r = m.timebase.handleGeneral(f.data(), 76, local + Ms);
                return r.type == Type::ignored && r.reason != nullptr;
            };
            expect(isIgnored(makeMessage(8, 99, m.ptp + Second)));
            expect(isIgnored(makeMessage(8, 100, m.ptp + Second, 8)));
            auto otherDomain = makeMessage(8, 100, m.ptp + Second);
            otherDomain[4] = 1;
            expect(isIgnored(otherDomain));

            const auto right = makeMessage(8, 100, m.ptp + Second);
            expect(m.timebase.handleGeneral(right.data(), 76, local + Ms).type == Type::accepted);
            // Only once.
            expect(isIgnored(right));
        }

        beginTest("A Follow_Up after the next Sync");
        {
            Master m;
            m.start();
            const auto a = makeMessage(0, 200), b = makeMessage(0, 201);
            const auto fa = makeMessage(8, 200, m.ptp + Second), fb = makeMessage(8, 201, m.ptp + 2 * Second);
            m.timebase.handleEvent(a.data(), 44, m.ptp + Offset + Second);
            m.timebase.handleEvent(b.data(), 44, m.ptp + Offset + 2 * Second);
            const auto now = m.ptp + Offset + 2 * Second + Ms;
            expect(m.timebase.handleGeneral(fa.data(), 76, now).type == Type::accepted);
            expect(m.timebase.handleGeneral(fb.data(), 76, now).type == Type::accepted);
            expect(m.error() == 0);
        }

        beginTest("Other, short and invalid messages");
        {
            Master m;
            m.start();
            const auto announce = makeMessage(11, 1);
            const auto followUp = makeMessage(8, m.sequenceId, m.ptp);
            auto invalid = makeMessage(8, 1);
            for (size_t i = 34; i < 44; ++i) invalid[i] = 0xff;
            expect(m.timebase.handleGeneral(announce.data(), 64, m.ptp + Offset).type == Type::nothing);
            expect(m.timebase.handleGeneral(followUp.data(), 43, m.ptp + Offset).type == Type::nothing);
            expect(m.timebase.handleGeneral(followUp.data(), 0, m.ptp + Offset).type == Type::nothing);
            expect(m.timebase.handleGeneral(invalid.data(), 76, m.ptp + Offset).type == Type::ignored);
            m.timebase.handleEvent(announce.data(), 33, m.ptp + Offset);
            expect(m.error() == 0);
        }

        beginTest("Replay of the test of 2026-12-01: no correction of the packets");
        {
            // Seconds since the packets were stamped, and how late the
            // Follow_Up was; the Mac's audio was 8.7 ppm fast. The previous
            // server corrected the packets 11 times.
            const std::map<int, int64_t> late{{550, 10'400'000}, {1321, 8'200'000}, {1343, 4'000'000}, {2054, 9'500'000},
                                              {2150, 9'800'000}, {2550, 10'300'000}, {2583, 10'200'000}, {3083, 10'300'000}};
            // Corrections, with the packets starting anew after each.
            const auto replay = [&](const bool sendsSyncs, const double ppm)
            {
                Master m;
                m.sendsSyncs = sendsSyncs;
                m.start();
                const auto limit = static_cast<int64_t>(25. / 3. * 1e6);
                int numCorrections = 0;
                auto packetStart = m.ptp;
                for (int second = 1; second <= 3200; ++second) {
                    const auto found = late.find(second);
                    m.tick(0, found == late.end() ? Ms / 4 : found->second);
                    const auto packets = static_cast<int64_t>(static_cast<double>(m.ptp - packetStart) * ppm * 1e-6);
                    if (std::abs(m.error() - packets) > limit) {
                        ++numCorrections;
                        packetStart = m.ptp;
                    }
                }
                return numCorrections;
            };

            expectEquals(replay(true, 0.), 0);
            expectEquals(replay(false, 0.), 0);
            // Only the drift remains: every 16 minutes.
            expectEquals(replay(true, 8.7), 3);
        }
    }
};

static PtpTimebaseTests ptpTimebaseTests;
