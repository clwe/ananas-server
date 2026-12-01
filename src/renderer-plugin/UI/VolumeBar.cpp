#include "VolumeBar.h"

namespace ananas::WFS::UI
{
    VolumeBar::VolumeBar(VolumeSetup &volumeSetupRef, std::function<juce::String()> getStatusCallback)
        : volumeSetup(volumeSetupRef),
          getStatus(std::move(getStatusCallback))
    {
        label.setText("Volume", juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(label);

        // A click on the track or a turn of the mouse wheel mustn't make the
        // room loud by accident: only dragging changes it.
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
        slider.setRange(LowestDb, Volume::MaxDb, Volume::StepDb);
        slider.setSkewFactorFromMidPoint(-20.);
        slider.setSliderSnapsToMousePosition(false);
        slider.setScrollWheelEnabled(false);
        slider.setDoubleClickReturnValue(false, 0.);
        slider.setTooltip("Hardware volume of all modules with an ADAU1966A. Stored on this computer, not in the "
                          "project; limited by the speaker layout (Speakers tab). The lowest position mutes.");
        slider.onValueChange = [this]
        {
            const auto value = static_cast<float>(slider.getValue());
            volumeSetup.setVolume(value <= LowestDb ? Volume::MutedDb : value);
            // Also if the limit kept it from changing.
            update();
        };
        addAndMakeVisible(slider);

        valueLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(valueLabel);
        statusLabel.setJustificationType(juce::Justification::centredLeft);
        statusLabel.setMinimumHorizontalScale(.7f);
        addAndMakeVisible(statusLabel);

        volumeSetup.addChangeListener(this);
        update();
        startTimerHz(4);
    }

    VolumeBar::~VolumeBar()
    {
        stopTimer();
        volumeSetup.removeChangeListener(this);
    }

    void VolumeBar::paint(juce::Graphics &g)
    {
        g.setColour(juce::Colours::black.withAlpha(.15f));
        g.drawHorizontalLine(0, 0.f, static_cast<float>(getWidth()));
    }

    void VolumeBar::resized()
    {
        auto bounds = getLocalBounds().reduced(8, 3);
        label.setBounds(bounds.removeFromLeft(70));
        slider.setBounds(bounds.removeFromLeft(300));
        valueLabel.setBounds(bounds.removeFromLeft(80));
        bounds.removeFromLeft(15);
        statusLabel.setBounds(bounds);
    }

    void VolumeBar::changeListenerCallback(juce::ChangeBroadcaster *)
    {
        update();
    }

    void VolumeBar::timerCallback()
    {
        update();
    }

    void VolumeBar::update()
    {
        const auto volume = volumeSetup.getVolume();
        const auto isMuted = volume <= Volume::MutedDb;

        slider.setValue(juce::jmax(LowestDb, volume), juce::dontSendNotification);
        valueLabel.setText(isMuted ? juce::String{"muted"} : juce::String{volume, 1} + " dB", juce::dontSendNotification);

        juce::StringArray texts;
        if (volumeSetup.getLimit() < Volume::MaxDb) {
            texts.add("Limit of this layout: " + juce::String{volumeSetup.getLimit(), 1} + " dB");
        }
        if (getStatus) texts.add(getStatus());
        texts.removeEmptyStrings();
        statusLabel.setText(texts.joinIntoString("; "), juce::dontSendNotification);
        statusLabel.setTooltip(statusLabel.getText());
    }
}
