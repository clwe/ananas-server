#include "SpeakerTableComponent.h"
#include "../LayoutCheck.h"
#include "../WFSUtils.h"
#include "../LayoutFile.h"
#include "../IemLayout.h"

namespace ananas::WFS::UI
{
    namespace
    {
        using ::ananas::UI::TableColumns;

        constexpr auto ColumnFlags = juce::TableHeaderComponent::visible
                                     | juce::TableHeaderComponent::resizable
                                     | juce::TableHeaderComponent::appearsOnColumnMenu;

        enum ColumnIds
        {
            speakerColumnId = 1,
            xColumnId,
            yColumnId,
            zColumnId,
            facingColumnId,
            tiltColumnId,
            roleColumnId,
            moduleColumnId,
            outputColumnId,
            problemsColumnId,
            testColumnId,
        };

        const TableColumns::ColumnHeader SpeakerColumn{speakerColumnId, "Speaker", 70, 30, -1, ColumnFlags, juce::Justification::centred};
        const TableColumns::ColumnHeader TestColumn{testColumnId, "Noise", 60, 50, -1, ColumnFlags, juce::Justification::centred};
        const TableColumns::ColumnHeader XColumn{xColumnId, "x (m)", 80, 30, -1, ColumnFlags, juce::Justification::centredRight};
        const TableColumns::ColumnHeader YColumn{yColumnId, "y (m)", 80, 30, -1, ColumnFlags, juce::Justification::centredRight};
        const TableColumns::ColumnHeader ZColumn{zColumnId, "z (m)", 80, 30, -1, ColumnFlags, juce::Justification::centredRight};
        // Non-ASCII, so from UTF-8 (a plain char* label must be ASCII).
        const auto FacingLabel = juce::String::fromUTF8("Facing (\xc2\xb0)");
        const auto TiltLabel = juce::String::fromUTF8("Tilt (\xc2\xb0)");
        const TableColumns::ColumnHeader FacingColumn{facingColumnId, FacingLabel, 85, 30, -1, ColumnFlags, juce::Justification::centredRight};
        const TableColumns::ColumnHeader TiltColumn{tiltColumnId, TiltLabel, 75, 30, -1, ColumnFlags, juce::Justification::centredRight};
        const TableColumns::ColumnHeader RoleColumn{roleColumnId, "Role", 95, 60, -1, ColumnFlags, juce::Justification::centredLeft};
        const TableColumns::ColumnHeader ModuleColumn{moduleColumnId, "Module", 200, 30, -1, ColumnFlags, juce::Justification::centredLeft};
        const TableColumns::ColumnHeader OutputColumn{outputColumnId, "Output", 70, 30, -1, ColumnFlags, juce::Justification::centred};
        const TableColumns::ColumnHeader ProblemsColumn{problemsColumnId, "Problems", 400, 30, -1, ColumnFlags, juce::Justification::centredLeft};

        constexpr auto Info = static_cast<int>(LayoutProblem::Severity::info);
        constexpr auto Warning = static_cast<int>(LayoutProblem::Severity::warning);

        // Layout mode selector item IDs (0 is reserved by ComboBox).
        constexpr int LinearArrayItemId = 1;
        constexpr int CustomItemId = 2;

        // Module cell: the first item means "no module".
        constexpr int NoModuleItemId = 1;

        juce::String formatMetres(const float value)
        {
            return juce::String{value, 3};
        }

        juce::String formatDegrees(const float value)
        {
            return juce::String{value, 1};
        }

        juce::String getRoleName(const SpeakerRole role)
        {
            return role == SpeakerRole::subwoofer ? "Subwoofer" : "Full-range";
        }

        bool isEditableColumn(const int columnId)
        {
            return columnId >= xColumnId && columnId <= outputColumnId;
        }
    }

    //==========================================================================
    // Editable cells. JUCE reuses cell components for other rows, so each
    // cell keeps its current row, and its callbacks read it from there.

    // A number (x, y, z in metres; facing or tilt in degrees), committed on
    // return or when the editor loses focus.
    class SpeakerTableComponent::Table::NumberCell final : public juce::TextEditor
    {
    public:
        explicit NumberCell(Table &t) : table(t)
        {
            setMultiLine(false);
            setJustification(juce::Justification::centredRight);
            setInputRestrictions(0, "-0123456789.");
            onReturnKey = [this] { commit(); };
            onFocusLost = [this] { commit(); };
            onEscapeKey = [this] { show(row, column); };
        }

        void show(const int rowNumber, const int columnId)
        {
            row = rowNumber;
            column = columnId;
            // Don't overwrite what the user is typing.
            if (hasKeyboardFocus(true)) return;
            showValue();
        }

    private:
        void showValue()
        {
            const auto &r = table.rows[static_cast<size_t>(row)];
            switch (column) {
                case xColumnId: setText(formatMetres(r.x), juce::dontSendNotification);
                    break;
                case yColumnId: setText(formatMetres(r.y), juce::dontSendNotification);
                    break;
                case zColumnId: setText(formatMetres(r.z), juce::dontSendNotification);
                    break;
                case facingColumnId: setText(formatDegrees(r.facing.facingDegrees()), juce::dontSendNotification);
                    break;
                case tiltColumnId: setText(formatDegrees(r.facing.tiltDegrees()), juce::dontSendNotification);
                    break;
                default: break;
            }
        }

        void commit()
        {
            if (row >= table.getNumRows()) return;

            const auto &r = table.rows[static_cast<size_t>(row)];
            const auto text = getText().trim();
            if (text.isEmpty() || !text.containsAnyOf("0123456789")) {
                showValue();
                return;
            }

            const auto value = text.getFloatValue();
            switch (column) {
                case xColumnId:
                    if (table.onPositionEdited) table.onPositionEdited(r.index, {value, r.y});
                    break;
                case yColumnId:
                    if (table.onPositionEdited) table.onPositionEdited(r.index, {r.x, value});
                    break;
                case zColumnId:
                    if (table.onHeightEdited) table.onHeightEdited(r.index, value);
                    break;
                case facingColumnId:
                    if (table.onFacingEdited) table.onFacingEdited(r.index, Direction::fromAngles(value, r.facing.tiltDegrees()));
                    break;
                case tiltColumnId:
                    if (table.onFacingEdited) table.onFacingEdited(r.index, Direction::fromAngles(r.facing.facingDegrees(), value));
                    break;
                default: break;
            }
        }

        Table &table;
        int row = 0;
        int column = xColumnId;
    };

    // Item ID = role + 1.
    class SpeakerTableComponent::Table::RoleCell final : public juce::ComboBox
    {
    public:
        explicit RoleCell(Table &t) : table(t)
        {
            for (const auto role: {SpeakerRole::fullRange, SpeakerRole::subwoofer}) {
                addItem(getRoleName(role), static_cast<int>(role) + 1);
            }
            onChange = [this]
            {
                if (row >= table.getNumRows() || !table.onRoleEdited) return;
                table.onRoleEdited(table.rows[static_cast<size_t>(row)].index,
                                   static_cast<SpeakerRole>(getSelectedId() - 1));
            };
        }

        void show(const int rowNumber)
        {
            row = rowNumber;
            setSelectedId(static_cast<int>(table.rows[static_cast<size_t>(row)].role) + 1, juce::dontSendNotification);
        }

    private:
        Table &table;
        int row = 0;
    };

    // The module driving the speaker: the known modules, plus the current one
    // if it isn't known.
    class SpeakerTableComponent::Table::ModuleCell final : public juce::ComboBox
    {
    public:
        explicit ModuleCell(Table &t) : table(t)
        {
            onChange = [this] { commit(); };
        }

        void show(const int rowNumber)
        {
            row = rowNumber;
            const auto &r = table.rows[static_cast<size_t>(row)];

            clear(juce::dontSendNotification);
            ips.clear();

            addItem(juce::String::fromUTF8("–"), NoModuleItemId);
            ips.add({});

            for (const auto &m: table.modules) {
                ips.add(m.ip);
                addItem(m.label, ips.size());
            }
            if (r.moduleIp.isNotEmpty() && !ips.contains(r.moduleIp)) {
                ips.add(r.moduleIp);
                addItem(r.moduleIp + " (unknown)", ips.size());
            }

            setSelectedId(ips.indexOf(r.moduleIp) + 1, juce::dontSendNotification);
        }

    private:
        void commit()
        {
            if (row >= table.getNumRows() || !table.onModuleEdited) return;

            const auto &r = table.rows[static_cast<size_t>(row)];
            const auto ip = ips[getSelectedId() - 1];
            if (ip == r.moduleIp) return;

            // Keep the output if the new module has it; start at 0 otherwise.
            auto output = -1;
            if (ip.isNotEmpty()) {
                const auto *m = table.findModule(ip);
                output = m != nullptr && r.output >= 0 && r.output < m->numOutputs ? r.output : 0;
            }
            table.onModuleEdited(r.index, ip, output);
        }

        Table &table;
        int row = 0;
        // The IP of each item, by item ID - 1.
        juce::StringArray ips;
    };

    // The module output driving the speaker: the outputs the module has, plus
    // the current one if it doesn't have it.
    class SpeakerTableComponent::Table::OutputCell final : public juce::ComboBox
    {
    public:
        explicit OutputCell(Table &t) : table(t)
        {
            onChange = [this] { commit(); };
        }

        void show(const int rowNumber)
        {
            row = rowNumber;
            const auto &r = table.rows[static_cast<size_t>(row)];

            clear(juce::dontSendNotification);
            setEnabled(r.moduleIp.isNotEmpty());
            if (r.moduleIp.isEmpty()) return;

            const auto *m = table.findModule(r.moduleIp);
            const auto numOutputs = m != nullptr ? m->numOutputs : 0;
            // Item ID = output + 1.
            for (int output = 0; output < numOutputs; ++output) {
                addItem(juce::String{output}, output + 1);
            }
            if (r.output >= numOutputs) {
                addItem(juce::String{r.output} + " (doesn't exist)", r.output + 1);
            }

            setSelectedId(r.output + 1, juce::dontSendNotification);
        }

    private:
        void commit()
        {
            if (row >= table.getNumRows() || !table.onModuleEdited) return;

            const auto &r = table.rows[static_cast<size_t>(row)];
            const auto output = getSelectedId() - 1;
            if (output < 0 || output == r.output) return;
            table.onModuleEdited(r.index, r.moduleIp, output);
        }

        Table &table;
        int row = 0;
    };

    // Plays noise on the speaker, to check by ear how it's wired. Also
    // available with the linear array.
    class SpeakerTableComponent::Table::TestCell final : public juce::TextButton
    {
    public:
        explicit TestCell(Table &t) : table(t)
        {
            setTooltip("Plays pink noise on this speaker only, at the same level for every speaker, and silences "
                       "everything else. The volume sets how loud it is. Waits (...) until the module plays it.");
            onClick = [this]
            {
                if (row < table.getNumRows() && table.onTestClicked) {
                    table.onTestClicked(table.rows[static_cast<size_t>(row)].index);
                }
            };
        }

        void show(const int rowNumber)
        {
            row = rowNumber;
            const auto isTested = table.rows[static_cast<size_t>(row)].index == table.testedSpeaker;
            setToggleState(isTested, juce::dontSendNotification);
            setButtonText(!isTested ? "Play" : table.isTestPlaying ? "Stop" : "...");
        }

    private:
        Table &table;
        int row = 0;
    };

    //==========================================================================

    SpeakerTableComponent::SpeakerTableComponent(juce::ValueTree &dynamicTree,
                                                 juce::ValueTree &persistentTree,
                                                 CustomLayout &customLayoutRef,
                                                 SourceAreaSetup &sourceAreaSetupRef,
                                                 BassManagementSetup &bassManagementSetupRef,
                                                 std::function<void(LayoutMode)> onLayoutModeSelectedCallback,
                                                 std::function<void()> onConvertToCustomLayoutCallback,
                                                 std::function<const SpeakerLayout &()> getLayoutToSaveCallback,
                                                 std::function<void(std::vector<Speaker>, std::optional<float>, float)> onLayoutLoadedCallback,
                                                 std::function<juce::Point<float>()> getListenerPositionCallback)
        : customLayout(customLayoutRef),
          sourceAreaSetup(sourceAreaSetupRef),
          bassManagementSetup(bassManagementSetupRef),
          onLayoutModeSelected(std::move(onLayoutModeSelectedCallback)),
          onConvertToCustomLayout(std::move(onConvertToCustomLayoutCallback)),
          getLayoutToSave(std::move(getLayoutToSaveCallback)),
          onLayoutLoaded(std::move(onLayoutLoadedCallback)),
          getListenerPosition(std::move(getListenerPositionCallback)),
          speakerLayoutNode(dynamicTree.getChildWithName(Identifiers::SpeakerLayoutTreeType)),
          layoutNode(persistentTree.getChildWithName(Identifiers::LayoutTreeType)),
          modulesNode(persistentTree.getChildWithName(::ananas::Utils::Identifiers::ModulesParamID)),
          sourceAreaNode(persistentTree.getChildWithName(Identifiers::SourceAreaTreeType)),
          bassManagementNode(persistentTree.getChildWithName(Identifiers::BassManagementTreeType))
    {
        addAndMakeVisible(title);
        addAndMakeVisible(layoutModeLabel);
        addAndMakeVisible(layoutModeSelector);
        addAndMakeVisible(convertButton);
        addAndMakeVisible(saveButton);
        addAndMakeVisible(loadButton);
        addChildComponent(addSpeakerButton);
        addChildComponent(removeSpeakersButton);
        addChildComponent(assignModuleButton);
        addAndMakeVisible(removeModulesButton);
        removeModulesButton.setButtonText("Remove unused modules...");
        removeModulesButton.setTooltip("Forgets modules that are neither connected nor assigned, in the linear array or "
                                       "the custom layout. They come back when they connect.");
        removeModulesButton.onClick = [this] { showRemoveUnusedModules(); };
        addAndMakeVisible(table);
        addAndMakeVisible(layoutView);
        addAndMakeVisible(speakerTestButton);
        speakerTestButton.setButtonText("Speaker test");
        speakerTestButton.setTooltip("Click a speaker in the view to play pink noise on it, and again (or next to it) "
                                     "to stop. Everything else is silent meanwhile.");
        speakerTestButton.onClick = [this] { setSpeakerTestMode(speakerTestButton.getToggleState()); };
        addAndMakeVisible(speakerTestLabel);
        addAndMakeVisible(moduleProblemsLabel);

        title.setFont(juce::Font{juce::FontOptions{18.f, juce::Font::bold}});
        title.setJustificationType(juce::Justification::centredLeft);
        title.setText("Speakers", juce::dontSendNotification);

        layoutModeLabel.setText("Layout", juce::dontSendNotification);
        layoutModeLabel.setJustificationType(juce::Justification::centredRight);
        layoutModeSelector.addItem("Linear array", LinearArrayItemId);
        layoutModeSelector.addItem("Custom", CustomItemId);
        layoutModeSelector.onChange = [this]
        {
            if (onLayoutModeSelected) {
                onLayoutModeSelected(layoutModeSelector.getSelectedId() == CustomItemId ? LayoutMode::custom
                                                                                          : LayoutMode::linearArray);
            }
        };

        convertButton.setButtonText("Copy linear array to custom");
        convertButton.setTooltip("Replaces the custom layout with the speakers of the linear array, "
                                 "including their modules, and switches to it.");
        convertButton.onClick = [this]
        {
            confirmReplacingCustomLayout("The custom layout's speakers will be replaced by those of the linear array.",
                                         [this] { if (onConvertToCustomLayout) onConvertToCustomLayout(); });
        };

        saveButton.setButtonText("Save layout...");
        saveButton.setTooltip("Saves the speakers in use to a speaker layout file.");
        saveButton.onClick = [this] { saveLayout(); };

        loadButton.setButtonText("Load layout...");
        loadButton.setTooltip("Loads a speaker layout file (Ananas, or an IEM loudspeaker layout) into the "
                              "custom layout, and switches to it.");
        loadButton.onClick = [this] { loadLayout(); };

        addSpeakerButton.setButtonText("Add speaker");
        addSpeakerButton.onClick = [this] { customLayout.addSpeaker(); };

        assignModuleButton.setButtonText("Assign to module...");
        assignModuleButton.setTooltip("Assigns a module to the selected speakers: in table order, they get its "
                                      "outputs 0, 1, 2, ...");
        assignModuleButton.onClick = [this] { showAssignModuleMenu(); };

        removeSpeakersButton.setButtonText("Remove selected");
        removeSpeakersButton.onClick = [this]
        {
            // From the last, so the indices of the others stay valid.
            const auto selected = table.getSelectedRows();
            // Removing speakers moves the others to new indices.
            if (!selected.isEmpty() && stopSpeakerTest) stopSpeakerTest();
            for (int i = selected.size() - 1; i >= 0; --i) {
                customLayout.removeSpeaker(selected[i]);
            }
        };

        table.onPositionEdited = [this](const int index, const juce::Point<float> position)
        {
            customLayout.setPosition(index, position);
        };
        table.onHeightEdited = [this](const int index, const float z)
        {
            customLayout.setHeight(index, z);
        };
        table.onFacingEdited = [this](const int index, const Direction facing)
        {
            customLayout.setFacing(index, facing);
        };
        table.onModuleEdited = [this](const int index, const juce::String &ip, const int output)
        {
            customLayout.setModule(index, ip, output);
        };
        table.onRoleEdited = [this](const int index, const SpeakerRole role)
        {
            customLayout.setRole(index, role);
        };
        table.onTestClicked = [this](const int index) { toggleSpeakerTest(index); };

        sourceAreaXLabel.setText("Source area x (m)", juce::dontSendNotification);
        sourceAreaXLabel.setJustificationType(juce::Justification::centredRight);
        sourceAreaYLabel.setText("y (m)", juce::dontSendNotification);
        sourceAreaYLabel.setJustificationType(juce::Justification::centredRight);
        const auto areaTooltip = juce::String{"Where sources can be placed, from ... to; source positions map onto "
                                              "this area for all renderers, so changing it moves the sources with it."};
        for (auto *label: {&sourceAreaXLabel, &sourceAreaYLabel}) {
            label->setTooltip(areaTooltip);
            addAndMakeVisible(label);
        }
        for (auto *field: {&sourceAreaXFrom, &sourceAreaXTo, &sourceAreaYFrom, &sourceAreaYTo}) {
            field->setInputRestrictions(8, "-.0123456789");
            field->setJustification(juce::Justification::centredRight);
            field->setTooltip(areaTooltip);
            field->onReturnKey = [this] { applySourceAreaFields(); };
            field->onFocusLost = [this] { applySourceAreaFields(); };
            addAndMakeVisible(field);
        }

        const auto setUpBassField = [this](juce::Label &label, juce::TextEditor &field, const juce::String &text,
                                           const juce::String &tooltip)
        {
            label.setText(text, juce::dontSendNotification);
            label.setJustificationType(juce::Justification::centredRight);
            label.setTooltip(tooltip);
            addAndMakeVisible(label);
            field.setInputRestrictions(6, "-.0123456789");
            field.setJustification(juce::Justification::centredRight);
            field.setTooltip(tooltip);
            field.onReturnKey = [this] { applyBassManagementFields(); };
            field.onFocusLost = [this] { applyBassManagementFields(); };
            addAndMakeVisible(field);
        };
        setUpBassField(crossoverLabel, crossoverField, "Crossover (Hz)",
                       "With subwoofers: their lowpass, and the highpass of the full-range speakers (20 to 500 Hz). "
                       "Ambisonics modules only.");
        setUpBassField(subLevelLabel, subLevelField, "Sub level (dB)",
                       "Added to the subwoofers' computed gain, which makes them together as loud as the "
                       "full-range speakers' bass (16 at most in total).");
        setUpBassField(masterLevelLabel, masterLevelField, "Headroom (dB)",
                       "With subwoofers: attenuates all Ambisonics speakers, full-range and subwoofers alike (0 or "
                       "negative), so the subwoofers' gain doesn't make them clip.");
        filterModelLabel.setText("Sub filter", juce::dontSendNotification);
        filterModelLabel.setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(filterModelLabel);
        // Item ID = model + 1.
        filterModelSelector.addItem("Linkwitz-Riley 24 dB/oct", static_cast<int>(BassFilterModel::linkwitzRiley4) + 1);
        filterModelSelector.addItem("Linkwitz-Riley 12 dB/oct", static_cast<int>(BassFilterModel::linkwitzRiley2) + 1);
        filterModelSelector.addItem("Linear phase (adds latency)", static_cast<int>(BassFilterModel::linearPhase) + 1);
        filterModelSelector.setTooltip("For modules on speaker protocol 3; older ones always use Linkwitz-Riley "
                                       "24 dB/oct. Linear phase delays everything (7 ms at 100 Hz, 14 ms at 50 Hz) and "
                                       "works without the highpass.");
        filterModelSelector.onChange = [this] { applyBassManagementFields(); };
        addAndMakeVisible(filterModelSelector);

        maxVolumeLabel.setText("Max. volume (dB)", juce::dontSendNotification);
        maxVolumeLabel.setJustificationType(juce::Justification::centredRight);
        maxVolumeField.setInputRestrictions(7, "-.0123456789");
        maxVolumeField.setJustification(juce::Justification::centredRight);
        const auto setMaxVolume = [this]
        {
            if (maxVolumeField.getText().containsAnyOf("0123456789")) {
                customLayout.setMaxVolumeDb(maxVolumeField.getText().getFloatValue());
            }
            triggerAsyncUpdate();
        };
        maxVolumeField.onReturnKey = setMaxVolume;
        maxVolumeField.onFocusLost = setMaxVolume;
        for (auto *c: std::initializer_list<juce::SettableTooltipClient *>{&maxVolumeLabel, &maxVolumeField}) {
            c->setTooltip("How loud this room's amplifiers and speakers may get: limits the volume, with the linear "
                          "array too. Part of the custom layout and its file; 0 for no limit.");
        }
        addAndMakeVisible(maxVolumeLabel);
        addAndMakeVisible(maxVolumeField);

        listenerHeightLabel.setText("Ear height (m)", juce::dontSendNotification);
        listenerHeightLabel.setJustificationType(juce::Justification::centredRight);
        listenerHeightField.setInputRestrictions(7, "-.0123456789");
        listenerHeightField.setJustification(juce::Justification::centredRight);
        const auto setListenerHeight = [this]
        {
            if (listenerHeightField.isEnabled() && listenerHeightField.getText().containsAnyOf("0123456789")) {
                customLayout.setListenerHeight(listenerHeightField.getText().getFloatValue());
            }
            triggerAsyncUpdate();
        };
        listenerHeightField.onReturnKey = setListenerHeight;
        listenerHeightField.onFocusLost = setListenerHeight;
        for (auto *c: std::initializer_list<juce::SettableTooltipClient *>{&listenerHeightLabel, &listenerHeightField}) {
            c->setTooltip("Height of the listener's ears, measured from where the speakers' z is: e.g. 1.2 if z is "
                          "measured from the floor, 0 if from the ears. For Ambisonics (directions and delays); source "
                          "heights are relative to the ears. Part of the custom layout and its file.");
        }
        addAndMakeVisible(listenerHeightLabel);
        addAndMakeVisible(listenerHeightField);

        highpassMainsButton.setButtonText("Highpass full-range");
        highpassMainsButton.setTooltip("Without it, full-range speakers and subwoofers partly cancel around the "
                                       "crossover.");
        highpassMainsButton.onClick = [this] { applyBassManagementFields(); };
        addAndMakeVisible(highpassMainsButton);

        moduleProblemsLabel.setJustificationType(juce::Justification::topLeft);
        moduleProblemsLabel.setColour(juce::Label::textColourId, juce::Colours::darkorange.darker(.3f));

        // Selection is shared between the table and the view.
        table.onSelectionChanged = [this](const juce::SparseSet<int> &selection)
        {
            layoutView.setSelection(selection);
        };
        layoutView.onClicked = [this](const std::vector<LayoutView::ViewSpeaker> &speakers, const juce::ModifierKeys &modifiers)
        {
            if (speakerTestButton.getToggleState()) {
                if (!modifiers.isPopupMenu()) speakersClicked(speakers);
                return;
            }

            const auto index = speakers.empty() ? -1 : speakers.front().index;
            auto selection = table.getSelectedRows();
            if (modifiers.isCommandDown() || modifiers.isShiftDown()) {
                // Add or remove one speaker; empty space changes nothing.
                if (index < 0) return;
                if (selection.contains(index)) selection.removeRange({index, index + 1});
                else selection.addRange({index, index + 1});
            } else {
                selection.clear();
                if (index >= 0) selection.addRange({index, index + 1});
            }
            table.setSelectedRows(selection);
        };

        speakerLayoutNode.addListener(this);
        layoutNode.addListener(this);
        modulesNode.addListener(this);
        sourceAreaNode.addListener(this);
        bassManagementNode.addListener(this);
        update();
    }

    SpeakerTableComponent::~SpeakerTableComponent()
    {
        speakerLayoutNode.removeListener(this);
        layoutNode.removeListener(this);
        modulesNode.removeListener(this);
        sourceAreaNode.removeListener(this);
        bassManagementNode.removeListener(this);
        cancelPendingUpdate();
        stopTimer();
    }

    void SpeakerTableComponent::resized()
    {
        auto bounds = getLocalBounds().reduced(10);

        auto top = bounds.removeFromTop(30);
        title.setBounds(top.removeFromLeft(100));
        removeModulesButton.setBounds(top.removeFromLeft(220).reduced(2));
        loadButton.setBounds(top.removeFromRight(130).reduced(2));
        saveButton.setBounds(top.removeFromRight(130).reduced(2));
        top.removeFromRight(10);
        convertButton.setBounds(top.removeFromRight(220).reduced(2));
        top.removeFromRight(10);
        layoutModeSelector.setBounds(top.removeFromRight(140).reduced(2));
        layoutModeLabel.setBounds(top.removeFromRight(60));

        bounds.removeFromTop(5);
        if (addSpeakerButton.isVisible()) {
            auto buttons = bounds.removeFromBottom(30);
            addSpeakerButton.setBounds(buttons.removeFromLeft(120).reduced(2));
            removeSpeakersButton.setBounds(buttons.removeFromLeft(140).reduced(2));
            buttons.removeFromLeft(10);
            assignModuleButton.setBounds(buttons.removeFromLeft(160).reduced(2));
            bounds.removeFromBottom(5);
        }

        moduleProblemsLabel.setBounds(bounds.removeFromBottom(moduleProblemsLabel.getText().isEmpty() ? 0 : 80));

        // The table on the left, the view (and the source area under it) on
        // the right.
        auto right = bounds.removeFromRight(juce::roundToInt(static_cast<float>(bounds.getWidth()) * .42f));
        auto levels = right.removeFromBottom(30);
        auto filter = right.removeFromBottom(30);
        filterModelLabel.setBounds(filter.removeFromLeft(120));
        filterModelSelector.setBounds(filter.removeFromLeft(165).reduced(2));
        auto filterRowRest = filter;
        auto crossover = right.removeFromBottom(30);
        crossoverLabel.setBounds(crossover.removeFromLeft(120));
        crossoverField.setBounds(crossover.removeFromLeft(55).reduced(2));
        crossover.removeFromLeft(10);
        highpassMainsButton.setBounds(crossover.removeFromLeft(160));
        subLevelLabel.setBounds(levels.removeFromLeft(120));
        subLevelField.setBounds(levels.removeFromLeft(55).reduced(2));
        masterLevelLabel.setBounds(levels.removeFromLeft(105));
        masterLevelField.setBounds(levels.removeFromLeft(55).reduced(2));
        listenerHeightField.setBounds(levels.removeFromRight(55).reduced(2));
        listenerHeightLabel.setBounds(levels);
        auto area = right.removeFromBottom(30);
        right.removeFromBottom(5);
        auto testRow = right.removeFromTop(26);
        speakerTestButton.setBounds(testRow.removeFromLeft(115));
        speakerTestLabel.setBounds(testRow);
        layoutView.setBounds(right);
        maxVolumeField.setBounds(filterRowRest.removeFromRight(55).reduced(2));
        maxVolumeLabel.setBounds(filterRowRest.removeFromRight(115));
        sourceAreaXLabel.setBounds(area.removeFromLeft(120));
        sourceAreaXFrom.setBounds(area.removeFromLeft(55).reduced(2));
        sourceAreaXTo.setBounds(area.removeFromLeft(55).reduced(2));
        sourceAreaYLabel.setBounds(area.removeFromLeft(50));
        sourceAreaYFrom.setBounds(area.removeFromLeft(55).reduced(2));
        sourceAreaYTo.setBounds(area.removeFromLeft(55).reduced(2));
        bounds.removeFromRight(10);
        table.setBounds(bounds);
    }

    void SpeakerTableComponent::applySourceAreaFields()
    {
        sourceAreaSetup.setX(sourceAreaXFrom.getText().getFloatValue(), sourceAreaXTo.getText().getFloatValue());
        sourceAreaSetup.setY(sourceAreaYFrom.getText().getFloatValue(), sourceAreaYTo.getText().getFloatValue());
        // Show what was applied, also if nothing changed (e.g. invalid text).
        triggerAsyncUpdate();
    }

    void SpeakerTableComponent::applyBassManagementFields()
    {
        // Empty fields keep their value.
        const auto read = [](const juce::TextEditor &field, const float current)
        {
            const auto text = field.getText();
            return text.containsAnyOf("0123456789") ? text.getFloatValue() : current;
        };

        auto settings = bassManagementSetup.get();
        settings.crossoverHz = read(crossoverField, settings.crossoverHz);
        settings.subLevelDb = read(subLevelField, settings.subLevelDb);
        settings.masterLevelDb = read(masterLevelField, settings.masterLevelDb);
        settings.filterModel = static_cast<BassFilterModel>(filterModelSelector.getSelectedId() - 1);
        settings.highpassMains = highpassMainsButton.getToggleState();
        bassManagementSetup.set(settings);
        // Show what was applied, also if nothing changed.
        triggerAsyncUpdate();
    }

    void SpeakerTableComponent::timerCallback()
    {
        if (isShowing() && getListenerPosition) {
            layoutView.setListener(getListenerPosition());
        }
        updateSpeakerTest();
    }

    namespace
    {
        juce::String describeSpeaker(const LayoutView::ViewSpeaker &s)
        {
            return juce::String{s.index + 1} + " (" + juce::String{s.z, 2} + " m): "
                   + (s.moduleIp.isEmpty() ? juce::String{"no module"}
                                           : s.moduleIp + ", output " + juce::String{s.output});
        }
    }

    void SpeakerTableComponent::setSpeakerTestMode(const bool shouldBeOn)
    {
        speakerTestButton.setToggleState(shouldBeOn, juce::dontSendNotification);
        if (!shouldBeOn && stopSpeakerTest) stopSpeakerTest();
        updateSpeakerTest();
    }

    void SpeakerTableComponent::speakersClicked(const std::vector<LayoutView::ViewSpeaker> &speakers)
    {
        if (!startSpeakerTest || !stopSpeakerTest || !getSpeakerTestState) return;

        const auto play = [this](const int index)
        {
            // Show it in the table as well.
            juce::SparseSet<int> selection;
            selection.addRange({index, index + 1});
            table.setSelectedRows(selection);
            toggleSpeakerTest(index);
        };

        if (speakers.empty()) {
            stopSpeakerTest();
            updateSpeakerTest();
        } else if (speakers.size() == 1) {
            play(speakers.front().index);
        } else {
            // Above one another, seen from the top: the highest first.
            auto sorted = speakers;
            std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) { return a.z > b.z; });
            juce::PopupMenu menu;
            for (const auto &s: sorted) {
                menu.addItem(s.index + 1, describeSpeaker(s), true, s.index == getSpeakerTestState().speaker);
            }
            menu.showMenuAsync(juce::PopupMenu::Options(), [play, safe = SafePointer{this}](const int result)
            {
                // Not if the mode ended while the menu was open.
                if (result == 0 || safe == nullptr || !safe->speakerTestButton.getToggleState()) return;
                play(result - 1);
            });
        }
    }

    void SpeakerTableComponent::toggleSpeakerTest(const int index)
    {
        if (!startSpeakerTest || !stopSpeakerTest || !getSpeakerTestState) return;

        if (getSpeakerTestState().speaker == index) {
            stopSpeakerTest();
        } else if (const auto problem = startSpeakerTest(index); problem.isNotEmpty()) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                             juce::MessageBoxIconType::InfoIcon,
                                             "Can't play noise on speaker " + juce::String{index + 1},
                                             problem),
                                         nullptr);
        }
        updateSpeakerTest();
    }

    void SpeakerTableComponent::updateSpeakerTest()
    {
        if (!getSpeakerTestState) return;

        if (!isShowing()) {
            speakerTestButton.setToggleState(false, juce::dontSendNotification);
            if (stopSpeakerTest) stopSpeakerTest();
        }

        const auto state = getSpeakerTestState();
        table.setTestState(state);
        layoutView.setSpeakerTest(state);

        juce::String text;
        if (const auto *s = layoutView.findSpeaker(state.speaker)) {
            text = describeSpeaker(*s) + (state.isPlaying ? "" : ", waiting...");
        } else if (speakerTestButton.getToggleState()) {
            text = "Click a speaker below.";
        }
        speakerTestLabel.setText(text, juce::dontSendNotification);

        if (state.problem != shownTestProblem) {
            shownTestProblem = state.problem;
            if (state.problem.isNotEmpty()) {
                juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                                 juce::MessageBoxIconType::InfoIcon,
                                                 "The noise was stopped",
                                                 state.problem),
                                             nullptr);
            }
        }
    }

    // A change to one speaker comes as several notifications (one per
    // property); rebuild the table once, after all of them.
    void SpeakerTableComponent::valueTreePropertyChanged(juce::ValueTree &, const juce::Identifier &)
    {
        triggerAsyncUpdate();
    }

    void SpeakerTableComponent::valueTreeChildAdded(juce::ValueTree &, juce::ValueTree &)
    {
        triggerAsyncUpdate();
    }

    void SpeakerTableComponent::valueTreeChildRemoved(juce::ValueTree &, juce::ValueTree &, int)
    {
        triggerAsyncUpdate();
    }

    void SpeakerTableComponent::handleAsyncUpdate()
    {
        update();
    }

    void SpeakerTableComponent::update()
    {
        const auto isCustom = layoutModeFromString(layoutNode[Identifiers::LayoutModePropertyID].toString())
                              == LayoutMode::custom;

        layoutModeSelector.setSelectedId(isCustom ? CustomItemId : LinearArrayItemId, juce::dontSendNotification);
        addSpeakerButton.setVisible(isCustom);
        removeSpeakersButton.setVisible(isCustom);
        assignModuleButton.setVisible(isCustom);

        std::vector<ModuleOption> modules;
        // All known modules, so a speaker can keep (and be given) a module
        // that's offline; checkLayout warns about those.
        for (const auto &module: modulesNode) {
            const auto ip = module[::ananas::Utils::Identifiers::ModuleIpPropertyID].toString();
            const auto type = static_cast<::ananas::Utils::FirmwareType>(
                static_cast<int>(module[::ananas::Utils::Identifiers::ModuleFirmwareTypePropertyID]));
            const int numOutputs = module[::ananas::Utils::Identifiers::ModuleNumSpeakersPropertyID];
            const bool isConnected = module[::ananas::Utils::Identifiers::ModuleIsConnectedPropertyID];
            modules.push_back({ip,
                               ip + " (" + ::ananas::Utils::FirmwareTypeToString(type)
                               + (isConnected ? ")" : ", not connected)"),
                               numOutputs});
        }

        std::vector<Table::Row> rows;
        for (const auto &speaker: speakerLayoutNode) {
            if (!speaker.hasType(Identifiers::SpeakerTreeType)) continue;

            Table::Row row;
            row.index = speaker[Identifiers::SpeakerIndexPropertyID];
            row.x = speaker[Identifiers::SpeakerXPropertyID];
            row.y = speaker[Identifiers::SpeakerYPropertyID];
            row.z = speaker[Identifiers::SpeakerZPropertyID];
            row.facing = Direction{speaker[Identifiers::SpeakerFacingXPropertyID],
                                   speaker[Identifiers::SpeakerFacingYPropertyID],
                                   speaker[Identifiers::SpeakerFacingZPropertyID]}.normalised();
            row.moduleIp = speaker[Identifiers::SpeakerModuleIpPropertyID].toString();
            row.output = speaker[Identifiers::SpeakerOutputPropertyID];
            row.role = speakerRoleFromString(speaker[Identifiers::SpeakerRolePropertyID].toString());
            row.severity = speaker[Identifiers::SpeakerSeverityPropertyID];
            row.problems = juce::StringArray::fromLines(speaker[Identifiers::SpeakerProblemsPropertyID].toString());
            row.problems.removeEmptyStrings();
            rows.push_back(std::move(row));
        }

        std::vector<LayoutView::ViewSpeaker> viewSpeakers;
        for (const auto &row: rows) {
            viewSpeakers.push_back({row.index, {row.x, row.y}, row.z, row.facing, row.moduleIp, row.severity, row.output});
        }
        layoutView.setSpeakers(std::move(viewSpeakers));
        layoutView.setSelection(table.getSelectedRows());
        if (getListenerPosition) layoutView.setListener(getListenerPosition());
        if (!isTimerRunning()) startTimerHz(5);

        moduleOptions = modules;
        table.setRows(std::move(rows), std::move(modules), isCustom);

        const auto sourceArea = SourceArea{sourceAreaNode[Identifiers::SourceAreaXFromPropertyID],
                                           sourceAreaNode[Identifiers::SourceAreaXToPropertyID],
                                           sourceAreaNode[Identifiers::SourceAreaYFromPropertyID],
                                           sourceAreaNode[Identifiers::SourceAreaYToPropertyID]};
        layoutView.setExtraArea(sourceArea.getBounds());
        sourceAreaXFrom.setText(juce::String{sourceArea.xFrom, 2}, juce::dontSendNotification);
        sourceAreaXTo.setText(juce::String{sourceArea.xTo, 2}, juce::dontSendNotification);
        sourceAreaYFrom.setText(juce::String{sourceArea.yFrom, 2}, juce::dontSendNotification);
        sourceAreaYTo.setText(juce::String{sourceArea.yTo, 2}, juce::dontSendNotification);

        // Don't overwrite what the user is typing.
        const auto showNumber = [](juce::TextEditor &field, const float value)
        {
            if (!field.hasKeyboardFocus(true)) field.setText(juce::String{value, 1}, juce::dontSendNotification);
        };
        showNumber(crossoverField, bassManagementNode[Identifiers::BassCrossoverPropertyID]);
        showNumber(subLevelField, bassManagementNode[Identifiers::BassSubLevelPropertyID]);
        showNumber(maxVolumeField, customLayout.getLayout().getMaxVolumeDb());
        // The linear array's speakers are all at the listener's height.
        listenerHeightField.setEnabled(isCustom);
        if (!listenerHeightField.hasKeyboardFocus(true)) {
            listenerHeightField.setText(juce::String{static_cast<float>(speakerLayoutNode[Identifiers::ListenerHeightPropertyID]), 2},
                                        juce::dontSendNotification);
        }
        showNumber(masterLevelField, bassManagementNode[Identifiers::BassMasterLevelPropertyID]);
        filterModelSelector.setSelectedId(
            static_cast<int>(bassFilterModelFromString(bassManagementNode[Identifiers::BassFilterModelPropertyID].toString())) + 1,
            juce::dontSendNotification);
        highpassMainsButton.setToggleState(bassManagementNode[Identifiers::BassHighpassMainsPropertyID],
                                           juce::dontSendNotification);

        const auto moduleProblems = speakerLayoutNode[Identifiers::SpeakerLayoutModuleProblemsPropertyID].toString();
        moduleProblemsLabel.setText(moduleProblems, juce::dontSendNotification);
        moduleProblemsLabel.setTooltip(moduleProblems);
        resized();
    }

    void SpeakerTableComponent::showRemoveUnusedModules()
    {
        if (!getUnusedModules || !removeUnusedModules) return;

        const auto unused = getUnusedModules();
        if (unused.isEmpty()) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                             juce::MessageBoxIconType::InfoIcon,
                                             "Remove unused modules",
                                             "All known modules are connected or assigned."),
                                         nullptr);
            return;
        }

        juce::AlertWindow::showAsync(
            juce::MessageBoxOptions::makeOptionsOkCancel(
                juce::MessageBoxIconType::QuestionIcon,
                "Remove unused modules",
                "These modules are neither connected nor assigned:\n\n" + unused.joinIntoString("\n")
                + "\n\nRemove them? They come back when they connect.",
                "Remove", "Cancel"),
            [safeThis = juce::Component::SafePointer{this}, unused](const int result)
            {
                if (result == 1 && safeThis != nullptr) safeThis->removeUnusedModules(unused);
            });
    }

    void SpeakerTableComponent::showAssignModuleMenu()
    {
        const auto selected = table.getSelectedRows();
        if (selected.isEmpty()) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                             juce::MessageBoxIconType::InfoIcon,
                                             "Assign to module",
                                             "Select the speakers first (Shift- or Cmd-click for several)."),
                                         nullptr);
            return;
        }

        // Item IDs: 1 for "no module", module i at i + 2 (0 means cancelled).
        constexpr int noModuleItemId = 1;
        juce::PopupMenu menu;
        menu.addSectionHeader(juce::String{selected.size()} + " speaker" + (selected.size() == 1 ? "" : "s"));
        for (size_t i = 0; i < moduleOptions.size(); ++i) {
            const auto &m = moduleOptions[i];
            menu.addItem(static_cast<int>(i) + 2, m.label + ", " + juce::String{m.numOutputs} + " outputs");
        }
        menu.addSeparator();
        menu.addItem(noModuleItemId, "No module");

        std::vector<int> indices;
        for (int i = 0; i < selected.size(); ++i) {
            indices.push_back(selected[i]);
        }

        menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(&assignModuleButton),
                           [safeThis = juce::Component::SafePointer{this}, indices, options = moduleOptions](const int id)
                           {
                               if (safeThis == nullptr || id == 0) return;

                               const auto *module = id >= 2 ? &options[static_cast<size_t>(id - 2)] : nullptr;
                               const auto ip = module != nullptr ? module->ip : juce::String{};
                               const auto numOutputs = module != nullptr ? module->numOutputs : 0;

                               const auto numAssigned = safeThis->customLayout.assignOutputs(indices, ip, numOutputs);

                               if (module != nullptr && numAssigned < static_cast<int>(indices.size())) {
                                   juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                                                    juce::MessageBoxIconType::InfoIcon,
                                                                    "Assign to module",
                                                                    module->label + " has " + juce::String{numOutputs}
                                                                    + " outputs, so only the first " + juce::String{numAssigned}
                                                                    + " of the " + juce::String{indices.size()}
                                                                    + " selected speakers were assigned."),
                                                                nullptr);
                               }
                           });
    }

    void SpeakerTableComponent::confirmReplacingCustomLayout(const juce::String &message, std::function<void()> replace)
    {
        if (customLayout.getLayout().getSpeakers().empty()) {
            replace();
            return;
        }

        const auto options = juce::MessageBoxOptions()
                .withIconType(juce::MessageBoxIconType::QuestionIcon)
                .withTitle("Replace the custom layout?")
                .withMessage(message)
                .withButton("Replace")
                .withButton("Cancel")
                .withAssociatedComponent(this);

        juce::AlertWindow::showAsync(options, [safeThis = juce::Component::SafePointer{this},
                                               action = std::move(replace)](const int result)
        {
            // The first button returns 1.
            if (result == 1 && safeThis != nullptr) {
                action();
            }
        });
    }

    void SpeakerTableComponent::saveLayout()
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Save speaker layout",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("speaker-layout.json"),
            "*.json");

        const auto flags = juce::FileBrowserComponent::saveMode
                           | juce::FileBrowserComponent::canSelectFiles
                           | juce::FileBrowserComponent::warnAboutOverwriting;

        fileChooser->launchAsync(flags, [safeThis = juce::Component::SafePointer{this}](const juce::FileChooser &chooser)
        {
            const auto file = chooser.getResult();
            if (safeThis == nullptr || file == juce::File{} || !safeThis->getLayoutToSave) return;

            const auto json = LayoutFile::toJson(safeThis->getLayoutToSave());
            if (!file.withFileExtension("json").replaceWithText(json)) {
                juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                                 juce::MessageBoxIconType::WarningIcon,
                                                 "Couldn't save the speaker layout",
                                                 "Writing " + file.getFullPathName() + " failed."),
                                             nullptr);
            }
        });
    }

    void SpeakerTableComponent::loadLayout()
    {
        fileChooser = std::make_unique<juce::FileChooser>(
            "Load speaker layout",
            juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
            "*.json");

        const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

        fileChooser->launchAsync(flags, [safeThis = juce::Component::SafePointer{this}](const juce::FileChooser &chooser)
        {
            const auto file = chooser.getResult();
            if (safeThis == nullptr || file == juce::File{}) return;

            const auto text = file.loadFileAsString();

            // IEM layouts give directions; they need a radius and a centre first.
            if (const auto json = juce::JSON::parse(text); IemLayout::isIemLayout(json)) {
                safeThis->askIemPlacement(file.getFileName(), json);
                return;
            }

            safeThis->applyLoadedLayout(LayoutFile::fromJson(text), file.getFileName());
        });
    }

    void SpeakerTableComponent::askIemPlacement(const juce::String &fileName, const juce::var &json)
    {
        const auto listener = getListenerPosition ? getListenerPosition() : juce::Point<float>{0.f, -2.f};
        // Layouts with all radii 1 only give directions: ask for the real
        // distance. Others are in metres already: ask for a scale.
        const auto unitRadii = IemLayout::hasUnitRadii(json);

        auto *window = new juce::AlertWindow(
            "Import " + fileName,
            juce::String{"An IEM loudspeaker layout gives directions as seen from the listening position. "}
            + (unitRadii ? "All its radii are 1, so enter the real distance of the speakers from the centre. "
                         : "Its radii are multiplied by the scale below. ")
            + "The speakers are placed around the centre, facing it, without modules.",
            juce::MessageBoxIconType::QuestionIcon);

        window->addTextEditor("radius", unitRadii ? "2.0" : "1.0", unitRadii ? "Radius (m)" : "Scale radii by");
        window->addTextEditor("x", juce::String{listener.x, 3}, "Centre x (m)");
        window->addTextEditor("y", juce::String{listener.y, 3}, "Centre y (m)");
        window->addButton("Import", 1, juce::KeyPress{juce::KeyPress::returnKey});
        window->addButton("Cancel", 0, juce::KeyPress{juce::KeyPress::escapeKey});

        window->enterModalState(true, juce::ModalCallbackFunction::create(
                                    [safeThis = juce::Component::SafePointer{this}, window, json, fileName](const int result)
                                    {
                                        // Runs before the window is deleted.
                                        if (result != 1 || safeThis == nullptr) return;

                                        const auto scale = window->getTextEditorContents("radius").getFloatValue();
                                        const juce::Point<float> centre{
                                            window->getTextEditorContents("x").getFloatValue(),
                                            window->getTextEditorContents("y").getFloatValue()
                                        };
                                        safeThis->applyLoadedLayout(IemLayout::read(json, centre, scale), fileName);
                                    }),
                                true);
    }

    void SpeakerTableComponent::applyLoadedLayout(LayoutFile::ReadResult result, const juce::String &fileName)
    {
        if (!result.wasLoaded()) {
            juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                             juce::MessageBoxIconType::WarningIcon,
                                             "Couldn't load " + fileName,
                                             result.errors.joinIntoString("\n")),
                                         nullptr);
            return;
        }

        confirmReplacingCustomLayout(
            "The custom layout's speakers will be replaced by those in " + fileName + ".",
            [safeThis = juce::Component::SafePointer{this}, speakers = std::move(result.speakers),
                maxVolumeDb = result.maxVolumeDb, listenerHeight = result.listenerHeight, warnings = result.warnings, fileName]
            {
                if (safeThis == nullptr || !safeThis->onLayoutLoaded) return;
                safeThis->onLayoutLoaded(speakers, maxVolumeDb, listenerHeight);

                if (!warnings.isEmpty()) {
                    juce::AlertWindow::showAsync(juce::MessageBoxOptions::makeOptionsOk(
                                                     juce::MessageBoxIconType::InfoIcon,
                                                     "Loaded " + fileName,
                                                     warnings.joinIntoString("\n")),
                                                 nullptr);
                }
            });
    }

    //==========================================================================

    SpeakerTableComponent::Table::Table()
    {
        addAndMakeVisible(table);

        addColumn(SpeakerColumn);
        addColumn(TestColumn);
        addColumn(XColumn);
        addColumn(YColumn);
        addColumn(ZColumn);
        addColumn(FacingColumn);
        addColumn(TiltColumn);
        addColumn(RoleColumn);
        addColumn(ModuleColumn);
        addColumn(OutputColumn);
        addColumn(ProblemsColumn);

        table.setModel(this);
        table.setOutlineThickness(1);
        table.setMultipleSelectionEnabled(true);
    }

    void SpeakerTableComponent::Table::setRows(std::vector<Row> newRows, std::vector<ModuleOption> newModules,
                                               const bool isEditable)
    {
        rows = std::move(newRows);
        modules = std::move(newModules);
        editable = isEditable;
        table.updateContent();
        table.repaint();
    }

    void SpeakerTableComponent::Table::setTestState(const SpeakerTestState &state)
    {
        if (state.speaker == testedSpeaker && state.isPlaying == isTestPlaying) return;

        testedSpeaker = state.speaker;
        isTestPlaying = state.isPlaying;
        table.updateContent();
    }

    juce::SparseSet<int> SpeakerTableComponent::Table::getSelectedRows() const
    {
        return table.getSelectedRows();
    }

    void SpeakerTableComponent::Table::setSelectedRows(const juce::SparseSet<int> &selection)
    {
        table.setSelectedRows(selection);
    }

    void SpeakerTableComponent::Table::selectedRowsChanged(int)
    {
        if (onSelectionChanged) onSelectionChanged(table.getSelectedRows());
    }

    int SpeakerTableComponent::Table::getNumRows()
    {
        return static_cast<int>(rows.size());
    }

    void SpeakerTableComponent::Table::paintRowBackground(juce::Graphics &g, const int rowNumber, int, int,
                                                          const bool rowIsSelected)
    {
        if (rowIsSelected) {
            g.fillAll(juce::Colours::lightblue);
            return;
        }

        g.fillAll(rowNumber % 2 == 0 ? juce::Colour{0xffeeeeee} : juce::Colours::white);

        // Tint rows with problems, so they stand out in a long list.
        if (rowNumber < getNumRows() && rows[static_cast<size_t>(rowNumber)].severity >= Warning) {
            g.fillAll(findColour(warningColourId).withAlpha(.25f));
        }
    }

    void SpeakerTableComponent::Table::paintCell(juce::Graphics &g, const int rowNumber, const int columnId,
                                                 const int width, const int height, bool)
    {
        if (rowNumber >= getNumRows()) return;

        // Editable cells are drawn by their components.
        if (editable && isEditableColumn(columnId)) return;

        const auto &row = rows[static_cast<size_t>(rowNumber)];
        juce::String text;

        switch (columnId) {
            case speakerColumnId: text = juce::String{row.index + 1};
                break;
            case xColumnId: text = formatMetres(row.x);
                break;
            case yColumnId: text = formatMetres(row.y);
                break;
            case zColumnId: text = formatMetres(row.z);
                break;
            case facingColumnId: text = formatDegrees(row.facing.facingDegrees());
                break;
            case tiltColumnId: text = formatDegrees(row.facing.tiltDegrees());
                break;
            case roleColumnId: text = getRoleName(row.role);
                break;
            case moduleColumnId: text = row.moduleIp.isEmpty() ? juce::String::fromUTF8("–") : row.moduleIp;
                break;
            case outputColumnId: text = row.output < 0 ? juce::String::fromUTF8("–") : juce::String{row.output};
                break;
            case problemsColumnId:
                if (!row.problems.isEmpty()) {
                    text = row.problems[0];
                    if (row.problems.size() > 1) {
                        text << " (+" << (row.problems.size() - 1) << " more)";
                    }
                }
                break;
            default: break;
        }

        const auto isInfoOnly = columnId == problemsColumnId && row.severity == Info;
        g.setColour(findColour(textColourId).withAlpha(isInfoOnly ? .5f : 1.f));
        g.setFont(juce::Font{juce::FontOptions{14.f}});
        g.drawText(text, 2, 0, width - 4, height, getJustification(columnId), true);
    }

    juce::Component *SpeakerTableComponent::Table::refreshComponentForCell(const int rowNumber, const int columnId, bool,
                                                                           juce::Component *existing)
    {
        if (columnId == testColumnId && rowNumber < getNumRows()) {
            auto *cell = dynamic_cast<TestCell *>(existing);
            if (cell == nullptr) {
                delete existing;
                cell = new TestCell{*this};
            }
            cell->show(rowNumber);
            return cell;
        }

        const auto wantsComponent = editable && rowNumber < getNumRows()
                                    && isEditableColumn(columnId);

        if (!wantsComponent) {
            delete existing;
            return nullptr;
        }

        if (columnId == roleColumnId) {
            auto *cell = dynamic_cast<RoleCell *>(existing);
            if (cell == nullptr) {
                delete existing;
                cell = new RoleCell{*this};
            }
            cell->show(rowNumber);
            return cell;
        }

        if (columnId != moduleColumnId && columnId != outputColumnId) {
            auto *cell = dynamic_cast<NumberCell *>(existing);
            if (cell == nullptr) {
                delete existing;
                cell = new NumberCell{*this};
            }
            cell->show(rowNumber, columnId);
            return cell;
        }

        if (columnId == moduleColumnId) {
            auto *cell = dynamic_cast<ModuleCell *>(existing);
            if (cell == nullptr) {
                delete existing;
                cell = new ModuleCell{*this};
            }
            cell->show(rowNumber);
            return cell;
        }

        auto *cell = dynamic_cast<OutputCell *>(existing);
        if (cell == nullptr) {
            delete existing;
            cell = new OutputCell{*this};
        }
        cell->show(rowNumber);
        return cell;
    }

    juce::String SpeakerTableComponent::Table::getCellTooltip(const int rowNumber, int)
    {
        if (rowNumber >= getNumRows()) return {};
        return rows[static_cast<size_t>(rowNumber)].problems.joinIntoString("\n");
    }

    void SpeakerTableComponent::Table::resized()
    {
        table.setBounds(getLocalBounds());
    }

    const SpeakerTableComponent::ModuleOption *SpeakerTableComponent::Table::findModule(const juce::String &ip) const
    {
        for (const auto &m: modules) {
            if (m.ip == ip) return &m;
        }
        return nullptr;
    }
}
