#ifndef WFSUTILS_H
#define WFSUTILS_H

#include <limits.h>
#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <AnanasUtils.h>

namespace ananas::WFS
{
    enum CommandIDs
    {
        SwitchToWfsTab = 0x1001,
        SwitchToNetworkTab = 0x1002,
        ToggleModuleSelectorDisplay = 0x1003,
        // RevealModuleSelector + 0 … 9
        RevealModuleSelector = 0x1004,
        SwitchToSpeakersTab = 0x1010
    };

    class Constants
    {
    public:
        constexpr static size_t NumSources{NUM_SOURCES};

        // Ambisonics: ACN channel order, SN3D normalisation, no
        // Condon-Shortley phase.
        constexpr static int AmbisonicOrder{4};
        constexpr static size_t NumAmbisonicChannels{(AmbisonicOrder + 1) * (AmbisonicOrder + 1)};
        // The Ambisonics stream has one more: the sub feed, for modules on
        // speaker protocol 3.
        constexpr static size_t NumAmbisonicsStreamChannels{NumAmbisonicChannels + 1};
        constexpr static size_t MaxNumModules{16};
        // Linear array: number of module slots and speaker spacing.
        constexpr static int MinNumSlots{1};
        constexpr static int DefaultNumSlots{8};
        constexpr static float MinSpeakerSpacingMetres{.05f};
        constexpr static float MaxSpeakerSpacingMetres{.3f};
        constexpr static float DefaultSpeakerSpacingMetres{.2f};
        // Largest |x| or |y| of a speaker or a source that WFS modules
        // accept: ±10 m on speaker protocol 1, ±2.25 m before that (MAX_X in
        // the firmware's faust/wfsParams.lib; those modules clamp source y to
        // -3 ... 10 m).
        constexpr static float MaxPositionMetres{10.f};
        constexpr static float LegacyMaxPositionMetres{2.25f};
        // The source area (see SourceArea): each axis at least this long.
        constexpr static float MinSourceAreaSizeMetres{1.f};

        // Speaker positions are resent if a module's announcement doesn't
        // echo what was sent (e.g. after a reboot), at most this often.
        constexpr static juce::uint32 SpeakerPositionResendIntervalMs{2000};
        // How often the volume is sent while it changes.
        constexpr static int VolumeIntervalMs{50};
        constexpr static float SpeakerPositionToleranceMetres{1e-3f};

        constexpr static int WFSMessengerThreadTimeout{1000};
    };

    enum class SourcePositionAxis : char
    {
        X = 'x',
        Y = 'y',
        // Height, in metres (not normalised); only Ambisonics uses it.
        Z = 'z'
    };

    class Params
    {
    public:
        struct Param
        {
            juce::StringRef id;
            juce::StringRef name;
        };

        struct RangedParamInt : Param
        {
            int minValue{0};
            int maxValue{0};
            int defaultValue{0};
        };

        struct RangedParamFloat : Param
        {
            juce::NormalisableRange<float> range;
            juce::NormalisableRange<double> rangeDouble;
            float defaultValue{0.f};
        };

        struct BoolParam : Param
        {
            bool defaultValue{true};
        };

        inline static const BoolParam ShowModuleSelectors{
            "showModuleSelectors",
            "Show module selectors",
            true
        };

        constexpr static float VirtualSourceDefaultX{.5f};
        constexpr static float VirtualSourceDefaultY{.5f};
        // Source height in metres above the listening plane. WFS is
        // horizontal and ignores it; Ambisonics encodes it as elevation.
        inline static const juce::NormalisableRange<float> VirtualSourceZRange{-2.f, 5.f, .001f};
        constexpr static float VirtualSourceDefaultZ{0.f};
        inline static const juce::NormalisableRange<float> VirtualSourcePositionRange{-1.f, 1.f, 1e-6f};

        // The Ambisonics listening point, in metres in the array frame, not
        // normalised: it stays put when the source area changes (e.g. at the
        // centre of a speaker dome). 2 m in front of the array by default.
        inline static const RangedParamFloat ListenerX{
            "listenerX",
            "Listener x",
            {-Constants::MaxPositionMetres, Constants::MaxPositionMetres, .001f},
            {-Constants::MaxPositionMetres, Constants::MaxPositionMetres, .001},
            0.f
        };

        inline static const RangedParamFloat ListenerY{
            "listenerY",
            "Listener y",
            {-Constants::MaxPositionMetres, Constants::MaxPositionMetres, .001f},
            {-Constants::MaxPositionMetres, Constants::MaxPositionMetres, .001},
            -2.f
        };

        struct ChoiceParam : Param
        {
            juce::StringArray choices;
            int defaultIndex{0};
        };

        inline static const ChoiceParam AmbisonicsInput{
            "ambisonicsInput",
            "Ambisonics input",
            {"Encode sources", "Pass-through (ACN/SN3D)"},
            0
        };

        // Distance cues of encoded Ambisonics sources (see DistanceFilter),
        // each switchable, e.g. for testing.
        inline static const BoolParam AmbisonicsDistanceDelay{
            "ambisonicsDistanceDelay",
            "Ambisonics distance delay",
            true
        };

        inline static const BoolParam AmbisonicsDistanceGain{
            "ambisonicsDistanceGain",
            "Ambisonics distance gain",
            true
        };

        inline static const BoolParam AmbisonicsDistanceLowpass{
            "ambisonicsDistanceLowpass",
            "Ambisonics distance lowpass",
            true
        };

        static constexpr int AmbisonicsInputEncode{0};
        static constexpr int AmbisonicsInputPassThrough{1};

        static juce::String getVirtualSourcePositionParamID(const uint index, SourcePositionAxis axis)
        {
            return "/vs/" + juce::String{index} + "/" + static_cast<char>(axis);
        }

        static juce::String getVirtualSourcePositionParamName(const uint index, SourcePositionAxis axis)
        {
            return "Virtual source " + juce::String{index + 1} + " " + static_cast<char>(axis);
        }

        static juce::String getSecondarySourcePositionParamID(const uint index, SourcePositionAxis axis)
        {
            return "/ss/" + juce::String{index} + "/" + static_cast<char>(axis);
        }

        static float getVirtualSourceDefaultX(const uint sourceIndex)
        {
            return -1.f + (2.f * (static_cast<float>(sourceIndex) + VirtualSourceDefaultX) / Constants::NumSources);
        }
    };

    class Strings
    {
    public:
        inline static const juce::StringRef WfsTabName{"WFS Control"};
        inline static const juce::StringRef NetworkTabName{"Network Overview"};
        inline static const juce::StringRef SpeakersTabName{"Speakers"};

        inline static const juce::StringRef TabsCommandCategoryName{"Tabs"};
        inline static const juce::StringRef SwitchToWfsTabShortName{"WFS Control tab"};
        inline static const juce::StringRef SwitchToWfsTabDescription{"Switches to the WFS Control tab"};
        inline static const juce::StringRef SwitchToNetworkTabShortName{"Network overview tab"};
        inline static const juce::StringRef SwitchToNetworkTabDescription{"Switches to the Network Overview tab"};
        inline static const juce::StringRef SwitchToSpeakersTabShortName{"Speakers tab"};
        inline static const juce::StringRef SwitchToSpeakersTabDescription{"Switches to the Speakers tab"};

        inline static const juce::StringRef OptionsCommandCategoryName{"Options"};
        inline static const juce::StringRef ToggleModuleSelectorsShortName{"Toggle module selectors"};
        inline static const juce::StringRef ToggleModuleSelectorsDescription{"Toggles display of module selector lists"};

        inline static const juce::StringRef ModulesCommandCategoryName{"Modules"};
        static juce::String getRevealModuleSelectorShortName(const int moduleID) { return "Module " + juce::String{moduleID}; }
        static juce::String getRevealModuleSelectorDescription(const int moduleID) { return "Reveal module selector " + juce::String{moduleID}; }

        inline static const juce::StringRef HideSourceText{"Hide this source"};
        inline static const juce::StringRef HideAllOtherSourcesText{"Hide all except this source"};
    };

    class Identifiers
    {
    public:
        inline static const juce::Identifier StaticTreeType{"WfsParameters"};

        inline static const juce::Identifier ArrayLayoutParamID{"ArrayLayout"};
        inline static const juce::Identifier ArraySlotNumSpeakersPropertyID{"slotNumSpeakers"};
        inline static const juce::Identifier ArrayNumRenderedSourcesPropertyID{"numRenderedSources"};
        inline static const juce::Identifier ArrayNumLimitingModulesPropertyID{"numLimitingModules"};
        inline static const juce::Identifier ArrayMaxWfsPositionPropertyID{"maxWfsPosition"};
        // The source area (see SourceArea), in the array layout for the UI,
        // and saved with the project.
        inline static const juce::Identifier SourceAreaTreeType{"SourceArea"};
        inline static const juce::Identifier SourceAreaXFromPropertyID{"xFrom"};
        inline static const juce::Identifier SourceAreaXToPropertyID{"xTo"};
        inline static const juce::Identifier SourceAreaYFromPropertyID{"yFrom"};
        inline static const juce::Identifier SourceAreaYToPropertyID{"yTo"};

        inline static const juce::Identifier LinearArrayTreeType{"LinearArray"};
        inline static const juce::Identifier LinearArrayNumSlotsPropertyID{"numSlots"};
        inline static const juce::Identifier LinearArraySpeakerSpacingPropertyID{"speakerSpacing"};
        inline static const juce::Identifier LinearArraySlotTreeType{"Slot"};
        inline static const juce::Identifier LinearArraySlotIndexPropertyID{"index"};
        inline static const juce::Identifier LinearArraySlotModuleIpPropertyID{"moduleIp"};

        // See BassManagement; saved with the project.
        inline static const juce::Identifier BassManagementTreeType{"BassManagement"};
        inline static const juce::Identifier BassCrossoverPropertyID{"crossoverHz"};
        inline static const juce::Identifier BassHighpassMainsPropertyID{"highpassMains"};
        inline static const juce::Identifier BassSubLevelPropertyID{"subLevelDb"};
        inline static const juce::Identifier BassFilterModelPropertyID{"filterModel"};
        inline static const juce::Identifier BassMasterLevelPropertyID{"masterLevelDb"};

        // The speakers the renderers use, with the problems checkLayout()
        // found; derived, so mirrored in the dynamic tree.
        inline static const juce::Identifier SpeakerLayoutTreeType{"SpeakerLayout"};
        // A layout of explicitly placed speakers, saved with the project; its
        // Speaker children use the index, position, module and output
        // properties below.
        inline static const juce::Identifier CustomLayoutTreeType{"CustomLayout"};
        // The limit of the hardware volume, in dB, of the custom layout.
        inline static const juce::Identifier MaxVolumePropertyID{"maxVolumeDb"};
        // The height of the listener's ears, in metres, in the custom layout
        // and in the mirror of the one in use.
        inline static const juce::Identifier ListenerHeightPropertyID{"listenerHeight"};
        // Which layout the renderers use: the linear array or the custom one.
        inline static const juce::Identifier LayoutTreeType{"Layout"};
        inline static const juce::Identifier LayoutModePropertyID{"mode"};
        inline static const juce::Identifier SpeakerLayoutModuleProblemsPropertyID{"moduleProblems"};
        inline static const juce::Identifier SpeakerTreeType{"Speaker"};
        inline static const juce::Identifier SpeakerIndexPropertyID{"index"};
        inline static const juce::Identifier SpeakerXPropertyID{"x"};
        inline static const juce::Identifier SpeakerYPropertyID{"y"};
        inline static const juce::Identifier SpeakerZPropertyID{"z"};
        // The direction the speaker faces, a unit vector.
        inline static const juce::Identifier SpeakerFacingXPropertyID{"nx"};
        inline static const juce::Identifier SpeakerFacingYPropertyID{"ny"};
        inline static const juce::Identifier SpeakerFacingZPropertyID{"nz"};
        inline static const juce::Identifier SpeakerModuleIpPropertyID{"moduleIp"};
        inline static const juce::Identifier SpeakerOutputPropertyID{"output"};
        inline static const juce::Identifier SpeakerRolePropertyID{"role"};
        // Worst LayoutProblem::Severity of the speaker's problems, as an int;
        // -1 if there are none.
        inline static const juce::Identifier SpeakerSeverityPropertyID{"severity"};
        // The descriptions of the speaker's problems, one per line.
        inline static const juce::Identifier SpeakerProblemsPropertyID{"problems"};
    };

    class MenuItems
    {
    public:
        struct MenuItem
        {
            int id{0};
            juce::StringRef text;
        };

        constexpr static int HideSourceMenuID{1};
        constexpr static int HideOtherSourcesMenuID{2};
        constexpr static int ShowAllSourcesMenuID{INT_MAX};

        inline static const MenuItem HideSource{HideSourceMenuID, "Hide this Source"};
        inline static const MenuItem HideOtherSources{HideOtherSourcesMenuID, "Hide all except this Source"};

        inline static const juce::StringRef ShowSourceHeader{"Show source"};
        inline static const MenuItem ShowAllSources{ShowAllSourcesMenuID, "Show all sources"};
    };

    class Sockets
    {
    public:
        inline static const ananas::Utils::SenderThreadSocketParams VirtualSourceMessengerSocketParams{
            "Virtual Source Messenger",
            100,
            "224.4.224.5",
            49162,
            49162
        };

        static constexpr uint16_t SecondarySourceMessengerLocalPort{49163};
        static constexpr uint16_t SecondarySourceMessengerRemotePort{49163};

        inline static const ananas::Utils::SenderThreadSocketParams AmbisonicsStreamSocketParams{
            "Ananas Ambisonics Sender",
            100,
            "224.4.224.7",
            49153,
            49153
        };

        // Listener position and reference radius for Ambisonics modules.
        inline static const ananas::Utils::SenderThreadSocketParams AmbisonicsControlSocketParams{
            "Ambisonics Control Messenger",
            100,
            "224.4.224.5",
            49165,
            49165
        };
    };

    namespace UI
    {
        class Dimensions
        {
        public:
            constexpr static int SpeakerSpacingSectionHeight{50};
            constexpr static int AmbisonicsRowHeight{32};

            constexpr static float NodeDiameter{40.f};
            constexpr static float NodeHalfDiameter{NodeDiameter / 2.f};

            constexpr static int ModuleSelectorHeight{25};
        };

        class Shortcuts
        {
        public:
            constexpr static int SwitchToWfsTabKeycode{'['};
            constexpr static int SwitchToNetworkTabKeycode{']'};
            constexpr static int SwitchToSpeakersTabKeycode{'\\'};
            constexpr static int ToggleModuleSelectorsKeycode{'m'};
            constexpr static int RevealModuleSelectorListKeycode{'1'};
        };
    }
}

#endif //WFSUTILS_H
