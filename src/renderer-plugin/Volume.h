#ifndef VOLUME_H
#define VOLUME_H

#include <ClientInfo.h>
#include <juce_events/juce_events.h>

namespace ananas::WFS
{
    /**
     * The hardware volume of modules with an ADAU1966A (teensy-audiosync
     * docs/firmware-handover-volume.md): 0 dB (full level) down in steps of
     * 0.375 dB; the lowest value mutes.
     */
    namespace Volume
    {
        constexpr float StepDb = .375f;
        constexpr float MutedDb = -95.625f;
        constexpr float MaxDb = 0.f;
        // On a Mac that has no setting yet.
        constexpr float DefaultDb = -30.f;
        constexpr int MutedRegister = 255;

        // What a module reports for this volume; not a number is muted.
        int toRegister(float dB);

        float fromRegister(int value);
    }

    /**
     * The volume of all modules. Stored on this computer, in its own file,
     * not with the project: opening a project never changes it. The speaker
     * layout can limit it.
     */
    class VolumeSetup final : public juce::ChangeBroadcaster,
                              juce::Timer
    {
    public:
        // Reads the file; DefaultDb if it doesn't exist or isn't valid.
        explicit VolumeSetup(juce::File settingsFile = getDefaultFile());

        // Writes what isn't written yet.
        ~VolumeSetup() override;

        static juce::File getDefaultFile();

        [[nodiscard]] float getVolume() const;

        // Between muted and the limit, to the nearest step. Written to the
        // file a moment later.
        void setVolume(float dB);

        // A lower limit lowers the volume; a higher one doesn't raise it
        // again.
        void setLimit(float dB);

        [[nodiscard]] float getLimit() const;

        // Writes the file now, if something changed. Other settings in it are
        // kept.
        bool save();

    private:
        void timerCallback() override;

        juce::File file;
        float volume = Volume::DefaultDb;
        float limit = Volume::MaxDb;
        bool needsSaving = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VolumeSetup)
    };

    /**
     * Decides which modules to send the volume to: those that don't report it
     * yet, at once when it changes, then again every ResendIntervalMs.
     */
    class VolumeSender
    {
    public:
        // Modules announce themselves every 500 ms.
        static constexpr juce::uint32 ResendIntervalMs{700};

        juce::StringArray getTargets(const std::vector<ModuleList::Entry> &modules, int registerValue, juce::uint32 nowMs);

    private:
        struct Sent
        {
            int registerValue;
            juce::uint32 timeMs;
        };

        std::map<juce::String, Sent> sent;
    };

    // For the user: whether all modules have the volume; empty if there's
    // nothing to say.
    juce::String describeVolumeStatus(const std::vector<ModuleList::Entry> &modules, int registerValue);
}

#endif //VOLUME_H
