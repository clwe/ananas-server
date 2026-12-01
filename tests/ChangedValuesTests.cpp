#include <ChangedValues.h>
#include <thread>

class ChangedValuesTests final : public juce::UnitTest
{
public:
    ChangedValuesTests() : UnitTest("ChangedValues", "Renderer") {}

    void runTest() override
    {
        using ananas::WFS::ChangedValues;

        beginTest("All changed values at once, each only once, the latest");
        {
            ChangedValues v;
            for (const auto *id: {"a", "b", "c"}) v.add(id);
            expect(v.takeChanged().empty());

            v.set("c", 1.f);
            v.set("a", 2.f);
            v.set("a", 3.f);
            v.set("unknown", 4.f);
            expect(v.takeChanged() == ChangedValues::Values{{"a", 3.f}, {"c", 1.f}});
            expect(v.takeChanged().empty());
        }

        beginTest("One that keeps changing doesn't hold back the others");
        {
            ChangedValues v;
            v.add("a");
            v.add("b");
            for (int i = 0; i < 10; ++i) {
                v.set("a", static_cast<float>(i));
                v.set("b", static_cast<float>(-i));
                expectEquals(static_cast<int>(v.takeChanged().size()), 2);
            }
        }

        beginTest("What couldn't be sent is due again, with the latest value");
        {
            ChangedValues v;
            v.add("a");
            v.set("a", 1.f);
            v.takeChanged();
            v.set("a", 2.f);
            v.markChanged("a");
            v.markChanged("unknown");
            expect(v.takeChanged() == ChangedValues::Values{{"a", 2.f}});
        }

        beginTest("The last value always arrives, also if it's set while taking");
        {
            constexpr int last = 200000;
            ChangedValues v;
            v.add("a");
            std::atomic<bool> done{false};
            std::thread writer{[&]
            {
                const juce::String id{"a"};
                for (int i = 1; i <= last; ++i) v.set(id, static_cast<float>(i));
                done = true;
            }};

            auto received = 0.f;
            auto isOrdered = true;
            const auto take = [&]
            {
                for (const auto &[id, value]: v.takeChanged()) {
                    isOrdered = isOrdered && value >= received;
                    received = value;
                }
            };
            while (!done) take();
            writer.join();
            take();
            expectEquals(received, static_cast<float>(last));
            expect(isOrdered);
        }
    }
};

static ChangedValuesTests changedValuesTests;
