#ifndef CHANGEDVALUES_H
#define CHANGEDVALUES_H

#include <juce_core/juce_core.h>
#include <atomic>
#include <map>
#include <vector>

namespace ananas::WFS
{
    /**
     * The latest value of each of a fixed set of parameters, and which of them
     * changed since they were last taken. set() may be called from any thread,
     * including the audio thread: it doesn't allocate or lock.
     */
    class ChangedValues
    {
    public:
        using Values = std::vector<std::pair<juce::String, float>>;

        // Only before other threads use it.
        void add(const juce::String &id) { slots.try_emplace(id); }

        // Ignores unknown ids.
        void set(const juce::String &id, const float value)
        {
            if (const auto it = slots.find(id); it != slots.end()) {
                it->second.value.store(value);
                it->second.changed.store(true);
            }
        }

        // What changed since the last call. A value set meanwhile is either in
        // it, or in the next one.
        Values takeChanged()
        {
            Values values;
            for (auto &[id, slot]: slots) {
                // Reset first: a value set after this counts as changed again.
                if (slot.changed.exchange(false)) values.emplace_back(id, slot.value.load());
            }
            return values;
        }

        // For values that couldn't be sent: the latest ones are due again.
        void markChanged(const juce::String &id)
        {
            if (const auto it = slots.find(id); it != slots.end()) it->second.changed.store(true);
        }

    private:
        struct Slot
        {
            std::atomic<float> value{0.f};
            std::atomic<bool> changed{false};
        };

        std::map<juce::String, Slot> slots;
    };
}

#endif //CHANGEDVALUES_H
