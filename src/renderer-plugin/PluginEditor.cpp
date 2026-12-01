#include "PluginEditor.h"
#include <AnanasUtils.h>
#include "WFSUtils.h"

PluginEditor::PluginEditor(PluginProcessor &p)
    : AudioProcessorEditor(&p),
      tooltipWindow(this, ananas::UI::Timing::TooltipDelayTimeMs),
      networkOverview(
          getProcessor().getDynamicTree(),
          getProcessor().getPersistentTree(),
          *getProcessor().getServer().getSwitches(),
          *getProcessor().getServer().getClientList()
      ),
      wfsInterface(
          ananas::WFS::Constants::NumSources,
          getProcessor().getParamState(),
          getProcessor().getPersistentTree(),
          getProcessor().getDynamicTree(),
          getProcessor().getSourceAmplitudes(),
          [this](const int slot, const juce::String &moduleIP)
          {
              getProcessor().assignModuleToSlot(slot, moduleIP);
          },
          getProcessor().getLinearArraySetup()
      ),
      speakerTable(
          getProcessor().getDynamicTree(),
          getProcessor().getPersistentTree(),
          getProcessor().getCustomLayout(),
          getProcessor().getSourceAreaSetup(),
          getProcessor().getBassManagementSetup(),
          [this](const ananas::WFS::LayoutMode mode)
          {
              getProcessor().setLayoutMode(mode);
          },
          [this]
          {
              getProcessor().convertToCustomLayout();
          },
          [this]() -> const ananas::WFS::SpeakerLayout &
          {
              return getProcessor().getSpeakerLayout();
          },
          [this](std::vector<ananas::WFS::Speaker> speakers, const std::optional<float> maxVolumeDb,
                 const float listenerHeight)
          {
              getProcessor().loadCustomLayout(std::move(speakers), maxVolumeDb, listenerHeight);
          },
          [this]
          {
              return getProcessor().getListenerPosition();
          }
      ),
      volumeBar(getProcessor().getVolumeSetup(), [this] { return getProcessor().getVolumeStatus(); })
{
    juce::Desktop::getInstance().setDefaultLookAndFeel(&lookAndFeel);

    setLookAndFeel(&lookAndFeel);

    speakerTable.getUnusedModules = [this] { return getProcessor().getUnusedModules(); };
    speakerTable.removeUnusedModules = [this](const juce::StringArray &ips) { getProcessor().removeUnusedModules(ips); };
    speakerTable.startSpeakerTest = [this](const int speaker) { return getProcessor().startSpeakerTest(speaker); };
    speakerTable.stopSpeakerTest = [this] { getProcessor().stopSpeakerTest(); };
    speakerTable.getSpeakerTestState = [this] { return getProcessor().getSpeakerTestState(); };

    addAndMakeVisible(tabbedComponent);
    addAndMakeVisible(volumeBar);
    tabbedComponent.addTab(
        ananas::WFS::Strings::WfsTabName,
        juce::Colours::whitesmoke,
        &wfsInterface,
        false
    );
    tabbedComponent.addTab(
        ananas::WFS::Strings::NetworkTabName,
        juce::Colours::whitesmoke,
        &networkOverview,
        false
    );
    tabbedComponent.addTab(
        ananas::WFS::Strings::SpeakersTabName,
        juce::Colours::whitesmoke,
        &speakerTable,
        false
    );
    lookAndFeel.setNumberOfTabs(tabbedComponent.getNumTabs());

    setSize(ananas::UI::Dimensions::UiWidth, ananas::UI::Dimensions::UiHeight + ananas::WFS::UI::VolumeBar::Height);

#if SHOW_NO_NETWORK_OVERLAY
    getProcessor().getServer().addChangeListener(&wfsInterface);
    getProcessor().getServer().addChangeListener(&networkOverview);
    getProcessor().getServer().sendChangeMessage();
#endif

    commandManager.setFirstCommandTarget(this);
    commandManager.registerAllCommandsForTarget(this);
    addKeyListener(commandManager.getKeyMappings());
    setWantsKeyboardFocus(true);
}

PluginEditor::~PluginEditor()
{
    // Without the editor, nothing could stop the noise.
    getProcessor().stopSpeakerTest();

    juce::Desktop::getInstance().setDefaultLookAndFeel(nullptr);
    setLookAndFeel(nullptr);

#if SHOW_NO_NETWORK_OVERLAY
    getProcessor().getServer().removeChangeListener(&wfsInterface);
    getProcessor().getServer().removeChangeListener(&networkOverview);
#endif
}

void PluginEditor::paint(juce::Graphics &g)
{
    g.fillAll(getLookAndFeel().findColour(juce::ResizableWindow::backgroundColourId));
}

void PluginEditor::resized()
{
    lookAndFeel.setTotalWidth(getWidth());
    auto bounds{getLocalBounds()};
    volumeBar.setBounds(bounds.removeFromBottom(ananas::WFS::UI::VolumeBar::Height));
    tabbedComponent.setBounds(bounds);
}

juce::ApplicationCommandTarget *PluginEditor::getNextCommandTarget()
{
    return nullptr;
}

void PluginEditor::getAllCommands(juce::Array<int> &commands)
{
    commands.addArray({
        ananas::WFS::SwitchToWfsTab,
        ananas::WFS::SwitchToNetworkTab,
        ananas::WFS::SwitchToSpeakersTab,
        ananas::WFS::ToggleModuleSelectorDisplay
    });

    for (size_t m{0}; m < 10; m++) {
        commands.add(ananas::WFS::RevealModuleSelector + static_cast<int>(m));
    }
}

void PluginEditor::getCommandInfo(const juce::CommandID commandID, juce::ApplicationCommandInfo &result)
{
    switch (commandID) {
        case ananas::WFS::SwitchToWfsTab:
            result.setInfo(
                ananas::WFS::Strings::SwitchToWfsTabShortName,
                ananas::WFS::Strings::SwitchToWfsTabDescription,
                ananas::WFS::Strings::TabsCommandCategoryName,
                0);
            result.addDefaultKeypress(ananas::WFS::UI::Shortcuts::SwitchToWfsTabKeycode, juce::ModifierKeys::noModifiers);
            break;

        case ananas::WFS::SwitchToNetworkTab:
            result.setInfo(
                ananas::WFS::Strings::SwitchToNetworkTabShortName,
                ananas::WFS::Strings::SwitchToNetworkTabDescription,
                ananas::WFS::Strings::TabsCommandCategoryName,
                0);
            result.addDefaultKeypress(ananas::WFS::UI::Shortcuts::SwitchToNetworkTabKeycode, juce::ModifierKeys::noModifiers);
            break;

        case ananas::WFS::SwitchToSpeakersTab:
            result.setInfo(
                ananas::WFS::Strings::SwitchToSpeakersTabShortName,
                ananas::WFS::Strings::SwitchToSpeakersTabDescription,
                ananas::WFS::Strings::TabsCommandCategoryName,
                0);
            result.addDefaultKeypress(ananas::WFS::UI::Shortcuts::SwitchToSpeakersTabKeycode, juce::ModifierKeys::noModifiers);
            break;

        case ananas::WFS::ToggleModuleSelectorDisplay:
            result.setInfo(
                ananas::WFS::Strings::ToggleModuleSelectorsShortName,
                ananas::WFS::Strings::ToggleModuleSelectorsDescription,
                ananas::WFS::Strings::OptionsCommandCategoryName,
                wfsInterface.isVisible() ? 0 : juce::ApplicationCommandInfo::CommandFlags::isDisabled);
            result.addDefaultKeypress(ananas::WFS::UI::Shortcuts::ToggleModuleSelectorsKeycode, juce::ModifierKeys::noModifiers);
            break;

        default:
            const auto moduleID{commandID - ananas::WFS::RevealModuleSelector - 1};
            const auto moduleSelectorsAreVisible{
                getProcessor().getParamState().getRawParameterValue(ananas::WFS::Params::ShowModuleSelectors.id)->load() > .5f
            };
            result.setInfo(
                ananas::WFS::Strings::getRevealModuleSelectorShortName(moduleID),
                ananas::WFS::Strings::getRevealModuleSelectorDescription(moduleID),
                ananas::WFS::Strings::ModulesCommandCategoryName,
                wfsInterface.isVisible() && moduleSelectorsAreVisible ? 0 : juce::ApplicationCommandInfo::CommandFlags::isDisabled);
            result.addDefaultKeypress(
                ananas::WFS::UI::Shortcuts::RevealModuleSelectorListKeycode + commandID - ananas::WFS::RevealModuleSelector,
                juce::ModifierKeys::noModifiers
            );
            break;
    }
}

bool PluginEditor::perform(const InvocationInfo &info)
{
    switch (info.commandID) {
        case ananas::WFS::SwitchToWfsTab:
            tabbedComponent.setCurrentTabIndex(0);
            return true;

        case ananas::WFS::SwitchToNetworkTab:
            tabbedComponent.setCurrentTabIndex(1);
            return true;

        case ananas::WFS::SwitchToSpeakersTab:
            tabbedComponent.setCurrentTabIndex(2);
            return true;

        case ananas::WFS::ToggleModuleSelectorDisplay: {
            const auto showModuleSelectors{getProcessor().getParamState().getParameter(ananas::WFS::Params::ShowModuleSelectors.id)};
            showModuleSelectors->setValueNotifyingHost(fabsf(showModuleSelectors->getValue() - 1.f));
            return true;
        }

        default:
            wfsInterface.expandModuleList(info.commandID - ananas::WFS::RevealModuleSelector);
            return true;
    }
}

PluginProcessor &PluginEditor::getProcessor()
{
    return dynamic_cast<PluginProcessor &>(processor);
}

const PluginProcessor &PluginEditor::getProcessor() const
{
    return dynamic_cast<const PluginProcessor &>(processor);
}
