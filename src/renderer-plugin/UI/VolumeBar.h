#ifndef VOLUMEBAR_H
#define VOLUMEBAR_H

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Volume.h"

namespace ananas::WFS::UI
{
    /**
     * The volume of all modules, always visible: a slider, and whether the
     * modules have it.
     */
    class VolumeBar final : public juce::Component,
                            juce::ChangeListener,
                            juce::Timer
    {
    public:
        // Below this, the slider mutes.
        static constexpr float LowestDb = -60.f;
        static constexpr int Height = 34;

        VolumeBar(VolumeSetup &volumeSetup, std::function<juce::String()> getStatus);

        ~VolumeBar() override;

        void paint(juce::Graphics &g) override;

        void resized() override;

    private:
        void changeListenerCallback(juce::ChangeBroadcaster *) override;

        void timerCallback() override;

        void update();

        VolumeSetup &volumeSetup;
        std::function<juce::String()> getStatus;
        juce::Label label;
        juce::Slider slider;
        juce::Label valueLabel;
        juce::Label statusLabel;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(VolumeBar)
    };
}

#endif //VOLUMEBAR_H
