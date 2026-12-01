#include "Volume.h"

namespace ananas::WFS
{
    namespace
    {
        const juce::Identifier VolumeProperty{"volumeDb"};
        constexpr int SaveDelayMs = 500;

        bool hasVolume(const ModuleList::Entry &module)
        {
            return module.isConnected && module.info.volumeProtocol >= 1;
        }

        bool isNumber(const juce::var &v)
        {
            return v.isInt() || v.isInt64() || v.isDouble();
        }
    }

    namespace Volume
    {
        int toRegister(const float dB)
        {
            if (dB >= MaxDb) return 0;
            if (!(dB > MutedDb)) return MutedRegister;
            return juce::jmin(MutedRegister, static_cast<int>(-dB / StepDb + .5f));
        }

        float fromRegister(const int value)
        {
            return -StepDb * static_cast<float>(juce::jlimit(0, MutedRegister, value));
        }
    }

    juce::File VolumeSetup::getDefaultFile()
    {
        auto folder = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
        folder = folder.getChildFile("Application Support");
#endif
        return folder.getChildFile("Ananas").getChildFile("settings.json");
    }

    VolumeSetup::VolumeSetup(juce::File settingsFile) : file(std::move(settingsFile))
    {
        const auto saved = juce::JSON::parse(file.loadFileAsString())[VolumeProperty];
        if (isNumber(saved)) {
            volume = Volume::fromRegister(Volume::toRegister(static_cast<float>(saved)));
        }
    }

    VolumeSetup::~VolumeSetup()
    {
        stopTimer();
        save();
    }

    float VolumeSetup::getVolume() const
    {
        return volume;
    }

    void VolumeSetup::setVolume(const float dB)
    {
        // Rounded first; the limit is on a step.
        const auto newVolume = juce::jmin(limit, Volume::fromRegister(Volume::toRegister(dB)));
        if (juce::exactlyEqual(newVolume, volume)) return;

        volume = newVolume;
        needsSaving = true;
        startTimer(SaveDelayMs);
        sendChangeMessage();
    }

    void VolumeSetup::setLimit(const float dB)
    {
        // Towards the quieter step.
        const auto steps = dB >= Volume::MaxDb ? 0.f
                           : dB > Volume::MutedDb ? std::ceil(-dB / Volume::StepDb - 1e-3f)
                           : static_cast<float>(Volume::MutedRegister);
        const auto newLimit = Volume::fromRegister(static_cast<int>(steps));
        if (juce::exactlyEqual(newLimit, limit)) return;

        limit = newLimit;
        sendChangeMessage();
        if (volume > limit) setVolume(limit);
    }

    float VolumeSetup::getLimit() const
    {
        return limit;
    }

    bool VolumeSetup::save()
    {
        if (!needsSaving) return true;

        auto settings = juce::JSON::parse(file.loadFileAsString());
        if (!settings.isObject()) settings = juce::var{new juce::DynamicObject};
        settings.getDynamicObject()->setProperty(VolumeProperty, static_cast<double>(volume));

        file.getParentDirectory().createDirectory();
        // Replaces the file as a whole, so it's never half-written.
        if (!file.replaceWithText(juce::JSON::toString(settings))) {
            std::cerr << "Couldn't save the volume to " << file.getFullPathName() << std::endl;
            return false;
        }
        needsSaving = false;
        return true;
    }

    void VolumeSetup::timerCallback()
    {
        stopTimer();
        save();
    }

    juce::StringArray VolumeSender::getTargets(const std::vector<ModuleList::Entry> &modules, const int registerValue,
                                               const juce::uint32 nowMs)
    {
        juce::StringArray targets;

        for (const auto &module: modules) {
            if (!hasVolume(module)) {
                // Send at once when it's back.
                sent.erase(module.ip);
                continue;
            }

            const auto last = sent.find(module.ip);
            // Its report may be from before the last message, so it only
            // counts if nothing else was sent since.
            const auto isNew = last == sent.end() || last->second.registerValue != registerValue;
            if (!isNew && (module.info.volume == registerValue || nowMs - last->second.timeMs < ResendIntervalMs)) continue;

            sent[module.ip] = {registerValue, nowMs};
            targets.add(module.ip);
        }

        return targets;
    }

    juce::String describeVolumeStatus(const std::vector<ModuleList::Entry> &modules, const int registerValue)
    {
        juce::StringArray pending, without;
        for (const auto &module: modules) {
            if (!module.isConnected) continue;
            if (!hasVolume(module)) without.add(module.ip);
            else if (module.info.volume != registerValue) pending.add(module.ip);
        }

        juce::StringArray texts;
        if (!pending.isEmpty()) texts.add("Waiting for " + pending.joinIntoString(", "));
        if (!without.isEmpty()) texts.add("Not controlled: " + without.joinIntoString(", "));
        return texts.joinIntoString("; ");
    }
}
