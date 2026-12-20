#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <cstdint>
#include <utility>
#include <vector>

namespace om
{

enum Module : int
{
    ModGate = 0,
    ModEQ,
    ModComp,
    ModMulti,
    ModSat,
    ModReverb,
    ModStereo,
    ModClip,
    ModLimit,
    NumModules
};

const char* moduleName (int module);
const char* moduleShortName (int module);
const char* moduleDescription (int module);
const char* moduleEnableId (int module);
std::vector<const char*> moduleParamIds (int module);

/** One-line help shown in the status bar when hovering a control. */
const char* parameterHelp (const juce::String& paramId);

/** Which module a parameter belongs to (-1 for global / macro parameters). */
int moduleOfParameter (const juce::String& paramId);

//==============================================================================
// Processing order: 9 modules x 4-bit indices, shared lock-free with the audio thread.
using Order = uint64_t;

inline Order defaultOrder()
{
    Order packed = 0;
    for (int i = 0; i < NumModules; ++i)
        packed |= (Order) i << (4 * i);
    return packed;
}

inline int orderAt (Order packed, int position)
{
    return (int) ((packed >> (4 * position)) & 15u);
}

inline Order packOrder (const std::vector<int>& modules)
{
    Order packed = 0;
    for (size_t i = 0; i < modules.size(); ++i)
        packed |= (Order) modules[i] << (4 * i);
    return packed;
}

inline bool isValidOrder (Order packed)
{
    unsigned seen = 0;
    for (int i = 0; i < NumModules; ++i)
    {
        const int m = orderAt (packed, i);
        if (m >= NumModules || (seen & (1u << m)) != 0)
            return false;
        seen |= 1u << m;
    }
    return (packed >> (4 * NumModules)) == 0;
}

inline int positionOf (Order packed, int module)
{
    for (int i = 0; i < NumModules; ++i)
        if (orderAt (packed, i) == module)
            return i;
    return -1;
}

/** Moves a module to a new position, shifting the others. */
inline Order moveTo (Order packed, int module, int newPosition)
{
    std::vector<int> list;
    for (int i = 0; i < NumModules; ++i)
        if (orderAt (packed, i) != module)
            list.push_back (orderAt (packed, i));
    newPosition = juce::jlimit (0, (int) list.size(), newPosition);
    list.insert (list.begin() + newPosition, module);
    return packOrder (list);
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** Delivery targets based on published platform / broadcast specifications. */
struct DeliveryTarget
{
    const char* name;
    float lufs;     // integrated loudness target
    float ceiling;  // maximum true peak, dBTP
    const char* note;
};

const std::vector<DeliveryTarget>& deliveryTargets();

/** Streaming platforms used for the "playback gain" preview. */
struct Platform
{
    const char* name;
    float reference;   // normalisation reference, LUFS
    bool boostsQuiet;  // turns quiet tracks up (limited by headroom)
};

const std::vector<Platform>& platforms();

struct Preset
{
    const char* category;
    const char* name;
    const char* description;
    float targetLufs;   // suggested integrated loudness
    float ceiling;      // true-peak ceiling, dBTP
    float compGr;       // Learn: average gain reduction for the compressor, dB
    float mbGr;         // Learn: average gain reduction per multiband band, dB
    std::vector<std::pair<const char*, float>> values;
    std::vector<int> order; // empty = default order
};

const std::vector<Preset>& presets();
juce::StringArray presetCategories();

} // namespace om
