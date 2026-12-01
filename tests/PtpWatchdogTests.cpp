#include <PtpWatchdog.h>
#include <PtpTimebase.h>
#include <SwitchInfo.h>

namespace
{
    constexpr int64_t Second{1'000'000'000};

    // Recorded from a switch, after the time authority's time had jumped back:
    // one per second, in seconds.
    constexpr double RecordedTimes[]{
        281474976710168.500000, 3859797479.185000, 1152865145.652000, 281474972913586.468750,
        281474671330125.562500, 3510388172.032000, 912291068.194000, 133224663.774000,
        30899015.230000, 3901540445.928000, 1298044767.448000, 487141739.015000,
        7748708.926000, 5676781.324000, 4176490470.743000, 1662066037.611000,
        549565063.092000, 10309241.911000, 3672625637.527000, 931425383.184000,
        281474881289806.968750, 3599971656.200000, 1009738268.386000, 281474976672324.156250,
        281474794028862.000000, 3700868067.523000, 1134105952.747000, 79497184.927000,
        281474832666025.125000, 3797674199.479000, 1238157764.627000, 190837126.572000,
        281474934773346.000000, 3651907814.052000, 932565005.788000, 281474882748668.968750,
        3469959442.504000, 829014970.332000, 281474839122030.937500, 3565723571.580000,
        973400316.472000, 281474955236112.718750, 3545201112.040000, 787139044.634000,
        36359184.772000, 3685181249.130000, 281474850305391.187500, 2279310025.158000,
        281472820779609.187500, 220614810.205000, 281472440765115.000000, 468940534.972000,
        281473637536041.843750, 3298833828.780000, 281474502349973.875000, 3332263583.844000,
        738605512.748000, 537539945.937000, 16939286.624000, 3691104054.654000,
        281474849325989.843750, 2241082970.210000, 281473054253952.906250, 519942328.503000,
        281472735447747.718750, 1410923379.342000, 281474715806540.531250, 2868297897.589000,
        7986975.165000, 281474199071916.937500, 3648468885.617000, 1255131408.986000,
        229483967.346000, 281474945092597.687500, 3775865699.098000, 1164927336.792000,
        98934605.060000, 281474911165569.031250, 3798747921.416000, 1215978711.578000,
        149527003.275000, 281474887981848.468750, 3629418673.088000, 1002440011.068000,
        5491651.946000, 3563341340.687000, 820035587.664000, 281474912454988.437500,
        3550229174.597000, 928465848.799000, 281474937741804.250000, 3698753685.512000,
        1112728650.346000, 104531155.857000, 281474894734077.531250, 3792970945.518000,
        1065787518.024000, 24744625.309000, 3559510145.169000, 912428536.248000,
        281474913817174.406250, 3514230915.814000, 889634055.300000, 281474903615270.250000,
        3580408570.126000, 898062904.498000, 281474886501052.750000, 3576597568.104000,
        976565124.709000, 12973174.053000, 3553884833.769000, 908990413.302000,
        281474920036406.843750, 3479960211.079000, 281474942118375.218750, 3589217304.755000,
        881810837.716000, 281474861202306.250000, 3447871820.752000, 819328740.217000,
        6211666.290000, 3650437243.780000, 1030408299.931000
    };
}

class PtpWatchdogTests final : public juce::UnitTest
{
public:
    PtpWatchdogTests() : UnitTest("PtpWatchdog", "Server") {}

    void runTest() override
    {
        using ananas::Server::PtpWatchdog;

        // As the server sees them: too large to be a time is impossible.
        const auto toTime = [](const double s) -> std::optional<int64_t>
        {
            if (s >= 9.2e9) return {};
            return static_cast<int64_t>(s * 1e9);
        };

        beginTest("Recorded random times: reset after 10 s, once a minute, three times");
        {
            PtpWatchdog w;
            int64_t local = 1000 * Second;
            for (int i = 0; i < 60; ++i, local += Second) expect(!w.update(local + 7 * Second, local));

            std::vector<int> resets;
            auto second = 0;
            for (int round = 0; round < 3; ++round) {
                for (const auto t: RecordedTimes) {
                    if (w.update(toTime(t), local)) resets.push_back(second);
                    ++second;
                    local += Second;
                }
            }
            expect(resets == std::vector<int>{9, 69, 129});
            expectEquals(w.getNumResets(), 3);
        }

        beginTest("It starts afresh once times have been right for a while");
        {
            PtpWatchdog w;
            int64_t local = 0;
            auto random = juce::Random{1};
            const auto sendRandom = [&](const int n)
            {
                auto numResets = 0;
                for (int i = 0; i < n; ++i, local += Second) numResets += w.update(random.nextInt64() / 4, local);
                return numResets;
            };
            expectEquals(sendRandom(1000), 3);
            // Right, but not for long enough.
            for (int i = 0; i < 20; ++i, local += Second) w.update(local, local);
            expectEquals(sendRandom(1000), 0);
            for (int i = 0; i < 40; ++i, local += Second) w.update(local, local);
            expectEquals(sendRandom(1000), 3);
        }

        beginTest("Not if the time just changes");
        {
            PtpWatchdog w;
            int64_t local = 0, offset = 0;
            auto numResets = 0;
            // A new time base every 5 s, to and fro.
            for (int i = 0; i < 10000; ++i, local += Second) {
                if (i % 5 == 0) offset = (i % 2 == 0 ? 1 : -1) * (1000 + i) * Second;
                numResets += w.update(100000 * Second + local + offset, local);
            }
            expectEquals(numResets, 0);
        }

        beginTest("Not for late, lost or a few wrong messages");
        {
            PtpWatchdog w;
            auto random = juce::Random{2};
            auto numResets = 0;
            for (int64_t i = 0; i < 100000; ++i) {
                if (random.nextFloat() < .1f) continue;
                const auto isWrong = random.nextFloat() < .1f;
                // Up to 90 ms late; 100 ppm too fast.
                const auto late = static_cast<int64_t>(random.nextFloat() * 90e6);
                const auto ptp = i * Second + i * 100'000;
                numResets += w.update(isWrong ? std::nullopt : std::optional{ptp}, i * Second + late);
            }
            expectEquals(numResets, 0);

            // Every other one is wrong, and each differently.
            PtpWatchdog alternating;
            for (int64_t i = 0; i < 10000; ++i) {
                numResets += alternating.update(i % 2 == 0 ? std::nullopt : std::optional{i * Second}, i * Second);
                numResets += alternating.update(i % 3 == 0 ? random.nextInt64() / 4 : i * Second, i * Second);
            }
            expectEquals(numResets, 0);

            // The network was gone for an hour.
            expect(!w.update(5000 * Second, 200000 * Second));
            expect(!w.update(8600 * Second, 203600 * Second));
        }

        beginTest("Through the time base, with the messages' bytes");
        {
            ananas::Server::PtpTimebase timebase;
            PtpWatchdog w;
            int64_t local = 50 * Second;
            auto numResets = 0;
            for (size_t i = 0; i < 40; ++i, local += Second) {
                std::array<uint8_t, 76> m{};
                m[0] = 8;
                auto seconds = i < 20 ? static_cast<uint64_t>(i + 100) : static_cast<uint64_t>(RecordedTimes[i]);
                for (size_t b = 0; b < 6; ++b, seconds >>= 8) m[39 - b] = static_cast<uint8_t>(seconds & 0xff);

                const auto result = timebase.handleGeneral(m.data(), static_cast<int>(m.size()), local);
                const auto hasTime = result.timestamp.localTimeNs != 0;
                expect(hasTime != result.isTimeInvalid);
                const auto reset = w.update(hasTime ? std::optional{result.timestamp.ptpTimeNs} : std::nullopt, local);
                expect(!reset || i == 29);
                numResets += reset;
            }
            expectEquals(numResets, 1);

            // Neither a time nor an impossible one.
            std::array<uint8_t, 76> announce{};
            announce[0] = 11;
            const auto result = timebase.handleGeneral(announce.data(), 64, local);
            expect(result.timestamp.localTimeNs == 0 && !result.isTimeInvalid);
        }

        beginTest("The switch with the sender's address");
        {
            ananas::SwitchList list;
            list.setSwitch("switch_1", "192.168.10.1", "admin", "secret");
            list.setSwitch("switch_2", "192.168.10.2", "admin", "");
            expect(!list.requestPtpResetByAddress("192.168.10.3"));
            expect(!list.requestPtpResetByAddress("192.168.10.2"));
            expect(!list.requestPtpResetByAddress(""));
            expect(list.requestPtpResetByAddress("192.168.10.1"));
            expect(!list.takePtpResetRequest("switch_2"));
            expect(list.takePtpResetRequest("switch_1"));
            expect(!list.takePtpResetRequest("switch_1"));
        }
    }
};

static PtpWatchdogTests ptpWatchdogTests;
