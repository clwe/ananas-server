#ifndef RENDERLAYOUT_H
#define RENDERLAYOUT_H

#include <ClientInfo.h>
#include <juce_graphics/juce_graphics.h>
#include "SpeakerLayout.h"
#include "BassManagement.h"
#include "SourceArea.h"
#include "WFSUtils.h"

namespace ananas::WFS
{
    /**
     * What one module output gets: exactly what /ss/<j> sends (position, z,
     * facing, gain (0 if no speaker uses it), and on protocol 2 role and
     * crossover).
     */
    struct OutputGeometry
    {
        juce::Point<float> position;
        // Above the listener's ears.
        float z = 0.f;
        Direction facing;
        // Whether a speaker in the layout uses this output; unused outputs
        // are muted (on modules that support it).
        bool isUsed = false;
        // Linear; only applies while the output is used.
        float gain = 1.f;
        SpeakerRole role = SpeakerRole::fullRange;
        // Filtered by the module (protocol 2): lowpass for a subwoofer,
        // highpass for a full-range speaker; 0: none.
        float crossoverHz = 0.f;
    };

    inline bool operator==(const OutputGeometry &a, const OutputGeometry &b)
    {
        return a.position == b.position && juce::exactlyEqual(a.z, b.z) && a.facing == b.facing && a.isUsed == b.isUsed
               && juce::exactlyEqual(a.gain, b.gain) && a.role == b.role && juce::exactlyEqual(a.crossoverHz, b.crossoverHz);
    }

    inline bool operator!=(const OutputGeometry &a, const OutputGeometry &b)
    {
        return !(a == b);
    }

    // The speaker set id after `last` for /ss/id: never 0, which means
    // "nothing received" to a module.
    inline juce::uint32 nextSpeakerSetId(const juce::uint32 last)
    {
        return last == std::numeric_limits<juce::uint32>::max() ? 1 : last + 1;
    }

    // The largest |x| or |y| a module accepts for its speakers (WFS modules
    // also clamp source x to it), by the speaker protocol it announces.
    float getMaxPositionMetres(const ModuleInfo &info);

    // Whether the module can play an output as a subwoofer (Ambisonics modules
    // on speaker protocol 2).
    bool supportsSubwoofers(const ModuleInfo &info);

    // Whether the module plays the server's sub feed rather than filtering W
    // itself (Ambisonics modules on speaker protocol 3).
    bool usesSubFeed(const ModuleInfo &info);

    /**
     * What the renderers and modules need, derived from a SpeakerLayout and the module
     * list: each module's speaker positions, and the sources all WFS modules can
     * render; plus the source area, which the processor sets.
     */
    struct RenderLayout
    {
        static RenderLayout compute(const SpeakerLayout& speakerLayout, const std::vector<ModuleList::Entry> &modules,
                                    const BassManagement &bassManagement = {});

        [[nodiscard]] juce::var toVar() const;

        // Where sources can be; normalised source positions map onto it, for
        // all renderers. Not derived from the speakers: compute() leaves the
        // default.
        SourceArea sourceArea;
        // The sub feed and the filters the server applies.
        BassFilterSettings bassFilter;
        // Sources rendered by every assigned WFS module.
        int numRenderedSources{0};
        // Assigned WFS modules that render fewer sources than the plugin provides.
        int numLimitingModules{0};
        // One entry per output of every known module. Outputs no speaker
        // uses are at the origin, facing the listener, and not used.
        std::map<juce::String, std::vector<OutputGeometry>> moduleOutputs;
        // The smallest position limit of the assigned WFS modules
        // (getMaxPositionMetres); speakers and sources beyond it are clipped.
        float maxWfsPositionMetres{Constants::MaxPositionMetres};
        // Firmware type of each module referened by at least one speaker.
        std::map<juce::String, ::ananas::Utils::FirmwareType> assignedModuleTypes;

        /**
         * The used outputs of all assigned modules of one type.
         */
        [[nodiscard]] std::vector<OutputGeometry> getSpeakers(::ananas::Utils::FirmwareType firmwareType) const;

        // The positions of one module's outputs, e.g. for the legacy protocol.
        [[nodiscard]] static std::vector<juce::Point<float>> getPositions(const std::vector<OutputGeometry> &outputs);
    };
}

#endif //RENDERLAYOUT_H
