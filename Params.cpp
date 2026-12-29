#include "Params.h"

namespace om
{

//==============================================================================
const char* moduleName (int m)
{
    static const char* names[] = { "Gate", "Equaliser", "Compressor", "Multiband", "Saturation", "Reverb", "Stereo", "Clipper", "Limiter" };
    return names[juce::jlimit (0, NumModules - 1, m)];
}

const char* moduleShortName (int m)
{
    static const char* names[] = { "GATE", "EQ", "COMP", "MULTI", "SAT", "VERB", "STEREO", "CLIP", "LIMIT" };
    return names[juce::jlimit (0, NumModules - 1, m)];
}

const char* moduleDescription (int m)
{
    static const char* text[] = {
        "Downward expander. Lowers noise and hiss between phrases without chopping tails.",
        "Low cut, low shelf, bell and high shelf. Drag the points in the analyser above.",
        "RMS glue compressor with side-chain high-pass and auto (two-stage) release. Aim for 1-2 dB of reduction.",
        "Three-band compressor with phase-coherent Linkwitz-Riley crossovers. Controls boomy lows or harsh highs.",
        "4x oversampled (linear-phase) tape-style saturation with high-frequency de-emphasis. Unity gain at low levels.",
        "Subtle mastering ambience: a dense FDN room with pre-delay and filtered return. Keep the mix low.",
        "Mid/side width with mono low end below the Bass Mono frequency.",
        "8x oversampled soft clipper with anti-aliasing. Shaves transient peaks so the limiter works less.",
        "True-peak limiter: a slow linked stage holds the average level, a fast stage catches the peaks. Gain sets the loudness."
    };
    return text[juce::jlimit (0, NumModules - 1, m)];
}

const char* moduleEnableId (int m)
{
    static const char* ids[] = { "gtOn", "eqOn", "compOn", "mbOn", "satOn", "rvOn", "stOn", "clipOn", "limOn" };
    return ids[juce::jlimit (0, NumModules - 1, m)];
}

std::vector<const char*> moduleParamIds (int m)
{
    switch (m)
    {
        case ModGate:   return { "gtThresh", "gtRange", "gtRatio", "gtAttack", "gtHold", "gtRelease" };
        case ModEQ:     return { "eqLowCut", "eqLowFreq", "eqLowGain", "eqMidFreq", "eqMidGain", "eqMidQ", "eqHighType", "eqHighFreq", "eqHighGain" };
        case ModComp:   return { "compThresh", "compRatio", "compAttack", "compRelease", "compScHpf", "compMakeup", "compMix" };
        case ModMulti:  return { "mbXLow", "mbXHigh", "mbThrLow", "mbThrMid", "mbThrHigh", "mbRatio", "mbAttack", "mbRelease" };
        case ModSat:    return { "satDrive", "satWarmth", "satMix" };
        case ModReverb: return { "rvMix", "rvSize", "rvDecay", "rvPreDelay", "rvLowCut", "rvHighCut", "rvWidth" };
        case ModStereo: return { "stWidth", "Side level. 100% is unchanged, 0% is mono. Widening above 100% leaves the bass centred." };
        case ModClip:   return { "clipDrive", "clipCeiling" };
        case ModLimit:  return { "limGain", "limCeiling", "limStyle", "limRelease", "limLink" };
        default:        return {};
    }
}

int moduleOfParameter (const juce::String& id)
{
    for (int m = 0; m < NumModules; ++m)
    {
        if (id == moduleEnableId (m))
            return m;
        for (auto* p : moduleParamIds (m))
            if (id == p)
                return m;
    }
    return -1;
}

const char* parameterHelp (const juce::String& id)
{
    static const std::pair<const char*, const char*> help[] = {
        { "inGain",      "Gain into the chain. Use it to give the compressors a sensible level to work with." },
        { "outGain",     "Final trim after the limiter. Positive values are not needed: raise the limiter Gain instead." },
        { "lvlMatch",    "Plays the processed signal at the loudness of the input for a fair A/B. Switched off automatically during export." },
        { "tgtLufs",     "Integrated loudness that Learn aims for. -14 LUFS for most streaming, -16 for Apple Music." },
        { "mTone",       "Tilt EQ pivoting at 700 Hz (6 dB/oct shelves): left is darker and warmer, right is brighter, up to 3 dB at each end." },
        { "mPunch",      "Look-ahead transient shaper: right adds attack to drums (up to about +6 dB), left softens it. Sustain is left alone." },
        { "mGlue",       "Pushes the compressor harder (lower threshold, slightly higher ratio)." },
        { "mWidth",      "Scales the stereo width of the Stereo module. The low end stays mono below Bass Mono." },
        { "gtThresh",    "Signals below this level are turned down. Set it just above the noise floor." },
        { "gtRange",     "Maximum attenuation. 6-12 dB sounds natural; more becomes a hard gate." },
        { "gtRatio",     "Expansion ratio below the threshold. 2:1 is gentle." },
        { "gtAttack",    "How fast the gate opens. Short values keep transients intact." },
        { "gtHold",      "Time the gate stays open after the signal falls below the threshold." },
        { "gtRelease",   "How fast the gate closes. Longer values keep reverb tails natural." },
        { "eqLowCut",    "12 dB/oct high-pass. Removes sub-sonic rumble; 20-30 Hz for music, 80 Hz for voice." },
        { "eqLowFreq",   "Low-shelf frequency. 60-100 Hz shapes kick and bass weight." },
        { "eqLowGain",   "Low-shelf gain. Mastering moves are usually within +/-2 dB." },
        { "eqMidFreq",   "Bell frequency. Muddy mix: cut 100-300 Hz. Nasal: 250 Hz-1 kHz. Harsh: 2-3.5 kHz." },
        { "eqMidGain",   "Bell gain. Cut problems before boosting. If you need more than 2-4 dB, fix the mix instead." },
        { "eqMidQ",      "Bell width. Narrow for cuts, wide (Q below 1) for boosts sounds most natural." },
        { "eqHighType",  "Shelf levels off above its frequency. Air is a Baxandall curve: gentler, and it keeps rising to the very top." },
        { "eqHighFreq",  "High-band frequency. Shelf: 8-12 kHz. Air reaches half its gain here and all of it one octave higher." },
        { "eqHighGain",  "High-shelf gain. Watch for sibilance when boosting." },
        { "compThresh",  "Level where compression starts. Aim for 1-2 dB of gain reduction on the loudest parts." },
        { "compRatio",   "Mastering usually uses 1.2:1 to 2:1." },
        { "compAttack",  "Slower attack (20-50 ms) lets drum transients through for punch." },
        { "compRelease", "Set it to breathe with the groove. Too short pumps, too long flattens." },
        { "compScHpf",   "Side-chain high-pass: the detector ignores lows below this, so the kick does not pump the mix (60-150 Hz)." },
        { "compMakeup",  "Gain after the compressor. Usually left at 0: the limiter sets the final loudness." },
        { "compMix",     "Parallel compression: blends the compressed and dry signal." },
        { "mbXLow",      "Crossover between the low and mid bands." },
        { "mbXHigh",     "Crossover between the mid and high bands." },
        { "mbThrLow",    "Threshold of the low band. Controls boomy bass and kick." },
        { "mbThrMid",    "Threshold of the mid band." },
        { "mbThrHigh",   "Threshold of the high band. Tames harsh cymbals and sibilance." },
        { "mbRatio",     "Ratio shared by all three bands." },
        { "mbAttack",    "Attack of the mid band. The low band is slower and the high band faster automatically." },
        { "mbRelease",   "Release of the mid band. The low band is slower and the high band faster automatically." },
        { "satDrive",    "Amount of drive into the saturator." },
        { "satWarmth",   "Asymmetry: adds even harmonics for a warmer, tape-like tone. Highs are de-emphasised before saturating, so it stays clean." },
        { "satMix",      "Blend of saturated and clean signal." },
        { "rvMix",       "Amount of reverb added. 3-8% is plenty in mastering." },
        { "rvSize",      "Room size." },
        { "rvDecay",     "Reverb time (RT60). Keep it around 0.8-1.5 s for mastering." },
        { "rvPreDelay",  "Delay before the reverb starts. 20-40 ms keeps transients clear." },
        { "rvLowCut",    "Removes low end from the reverb so the bass stays tight." },
        { "rvHighCut",   "Darkens the reverb so it does not add harshness." },
        { "rvWidth",     "Stereo width of the reverb return." },
        { "stWidth",     "Side level. 100% is unchanged, 0% is mono." },
        { "stBassMono",  "Everything below this frequency is made mono. 20 Hz = off." },
        { "clipDrive",   "Drive into the soft clipper." },
        { "clipCeiling", "Output ceiling of the clipper." },
        { "limGain",     "Drive into the limiter. This sets the loudness of the master; Learn adjusts it for you." },
        { "limCeiling",  "Maximum true peak. -1 dBTP for streaming, -2 dBTP for loud masters (Spotify), -3 for vinyl." },
        { "limStyle",    "Clean: most transparent. Punch: keeps drums sharper. Loud: shortest look-ahead, for dense club masters." },
        { "limRelease",  "Recovery of the average (slow) stage. Peaks always recover fast. 80-200 ms suits most music." },
        { "limLink",     "Stereo link of the peak stage. 100% keeps the image fixed; 60-80% lets a hit on one side leave the other alone." },
        { "bypass",      "Compare with the untouched input, aligned in time. Turn on Level Match to compare at equal loudness." },
        { "dither",      "TPDF dither for the final export. Set it to the bit depth of the file and turn off dithering in the DAW." },
    };

    for (const auto& [key, text] : help)
        if (id == key)
            return text;
    return "";
}

//==============================================================================
namespace
{
    using Range = juce::NormalisableRange<float>;

    Range linear (float lo, float hi) { return Range (lo, hi); }

    Range skewed (float lo, float hi, float centre)
    {
        Range r (lo, hi);
        r.setSkewForCentre (centre);
        return r;
    }

    juce::AudioParameterFloatAttributes attrs (const juce::String& unit, int decimals, bool showSign = false)
    {
        return juce::AudioParameterFloatAttributes()
            .withLabel (unit)
            .withStringFromValueFunction ([unit, decimals, showSign] (float v, int) -> juce::String
            {
                if (unit == "Hz" && v >= 1000.0f)
                    return juce::String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz";
                auto number = decimals == 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals);
                if (showSign && v > 0.0f)
                    number = "+" + number;
                return unit.isEmpty() ? number : number + " " + unit;
            })
            .withValueFromStringFunction ([] (const juce::String& text)
            {
                auto v = text.getFloatValue();
                if (text.containsIgnoreCase ("khz"))
                    v *= 1000.0f;
                return v;
            });
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto addF = [&] (const char* id, const char* name, Range range, float def, const char* unit, int decimals, bool sign = false)
    {
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, range, def, attrs (unit, decimals, sign)));
    };

    auto addB = [&] (const char* id, const char* name, bool def)
    {
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, def));
    };

    // Global
    addF ("inGain",  "Input",  linear (-24.0f, 24.0f), 0.0f, "dB", 1, true);
    addF ("outGain", "Output", linear (-24.0f, 6.0f),  0.0f, "dB", 1, true);
    addB ("lvlMatch", "Level Match", false);
    addF ("tgtLufs", "Target", linear (-30.0f, -5.0f), -14.0f, "LUFS", 1);

    // Macros
    addF ("mTone",  "Tone",  linear (-100.0f, 100.0f), 0.0f, "", 0, true);
    addF ("mPunch", "Punch", linear (-100.0f, 100.0f), 0.0f, "", 0, true);
    addF ("mGlue",  "Glue",  linear (0.0f, 100.0f),    0.0f, "%", 0);
    addF ("mWidth", "Width", linear (-100.0f, 100.0f), 0.0f, "", 0, true);

    // Gate / expander
    addB ("gtOn", "Gate On", false);
    addF ("gtThresh",  "Threshold", linear (-80.0f, -20.0f),         -55.0f, "dB", 1);
    addF ("gtRange",   "Range",     linear (0.0f, 40.0f),             12.0f, "dB", 1);
    addF ("gtRatio",   "Ratio",     skewed (1.0f, 8.0f, 2.5f),         2.0f, ":1", 1);
    addF ("gtAttack",  "Attack",    skewed (0.1f, 20.0f, 2.0f),        2.0f, "ms", 1);
    addF ("gtHold",    "Hold",      skewed (0.0f, 500.0f, 80.0f),     50.0f, "ms", 0);
    addF ("gtRelease", "Release",   skewed (10.0f, 1000.0f, 200.0f), 200.0f, "ms", 0);

    // Equaliser
    addB ("eqOn", "EQ On", true);
    addF ("eqLowCut",   "Low Cut",   skewed (10.0f, 300.0f, 40.0f),      10.0f, "Hz", 0);
    addF ("eqLowFreq",  "Low Freq",  skewed (30.0f, 500.0f, 120.0f),    100.0f, "Hz", 0);
    addF ("eqLowGain",  "Low Gain",  linear (-12.0f, 12.0f),              0.0f, "dB", 1, true);
    addF ("eqMidFreq",  "Mid Freq",  skewed (150.0f, 8000.0f, 1000.0f), 1000.0f, "Hz", 0);
    addF ("eqMidGain",  "Mid Gain",  linear (-12.0f, 12.0f),              0.0f, "dB", 1, true);
    addF ("eqMidQ",     "Mid Q",     skewed (0.3f, 5.0f, 1.0f),           0.7f, "",   2);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "eqHighType", 1 }, "High Type", juce::StringArray { "Shelf", "Air" }, 0));
    addF ("eqHighFreq", "High Freq", skewed (2000.0f, 18000.0f, 7000.0f), 8000.0f, "Hz", 0);
    addF ("eqHighGain", "High Gain", linear (-12.0f, 12.0f),              0.0f, "dB", 1, true);

    // Compressor
    addB ("compOn", "Comp On", true);
    addF ("compThresh",  "Threshold", linear (-40.0f, 0.0f),           -18.0f, "dB", 1);
    addF ("compRatio",   "Ratio",     skewed (1.0f, 10.0f, 2.5f),        2.0f, ":1", 2);
    addF ("compAttack",  "Attack",    skewed (0.1f, 100.0f, 15.0f),     30.0f, "ms", 1);
    addF ("compRelease", "Release",   skewed (10.0f, 1000.0f, 200.0f), 200.0f, "ms", 0);
    addF ("compScHpf",   "SC HPF",    skewed (20.0f, 300.0f, 90.0f),   100.0f, "Hz", 0);
    addF ("compMakeup",  "Makeup",    linear (0.0f, 18.0f),              0.0f, "dB", 1);
    addF ("compMix",     "Mix",       linear (0.0f, 100.0f),           100.0f, "%",  0);

    // Multiband
    addB ("mbOn", "Multiband On", false);
    addF ("mbXLow",    "Low X-over",  skewed (40.0f, 600.0f, 150.0f),      150.0f, "Hz", 0);
    addF ("mbXHigh",   "High X-over", skewed (1000.0f, 12000.0f, 4000.0f), 4000.0f, "Hz", 0);
    addF ("mbThrLow",  "Low Thresh",  linear (-40.0f, 0.0f),               -20.0f, "dB", 1);
    addF ("mbThrMid",  "Mid Thresh",  linear (-40.0f, 0.0f),               -20.0f, "dB", 1);
    addF ("mbThrHigh", "High Thresh", linear (-40.0f, 0.0f),               -20.0f, "dB", 1);
    addF ("mbRatio",   "Ratio",       skewed (1.0f, 8.0f, 2.5f),             2.0f, ":1", 2);
    addF ("mbAttack",  "Attack",      skewed (1.0f, 100.0f, 20.0f),         20.0f, "ms", 1);
    addF ("mbRelease", "Release",     skewed (20.0f, 1000.0f, 250.0f),     250.0f, "ms", 0);

    // Saturation
    addB ("satOn", "Saturation On", false);
    addF ("satDrive",  "Drive",  linear (0.0f, 18.0f),   4.0f, "dB", 1);
    addF ("satWarmth", "Warmth", linear (0.0f, 100.0f),  0.0f, "%",  0);
    addF ("satMix",    "Mix",    linear (0.0f, 100.0f), 50.0f, "%",  0);

    // Reverb
    addB ("rvOn", "Reverb On", false);
    addF ("rvMix",      "Mix",       linear (0.0f, 30.0f),                 6.0f, "%",  1);
    addF ("rvSize",     "Size",      linear (0.0f, 100.0f),               50.0f, "%",  0);
    addF ("rvDecay",    "Decay",     skewed (0.2f, 4.0f, 1.2f),            1.2f, "s",  2);
    addF ("rvPreDelay", "Pre-delay", linear (0.0f, 80.0f),                20.0f, "ms", 0);
    addF ("rvLowCut",   "Low Cut",   skewed (50.0f, 1000.0f, 250.0f),    250.0f, "Hz", 0);
    addF ("rvHighCut",  "High Cut",  skewed (2000.0f, 16000.0f, 7000.0f), 7000.0f, "Hz", 0);
    addF ("rvWidth",    "Width",     linear (0.0f, 100.0f),              100.0f, "%",  0);

    // Stereo
    addB ("stOn", "Stereo On", true);
    addF ("stWidth",    "Width",     linear (0.0f, 200.0f),         100.0f, "%",  0);
    addF ("stBassMono", "Bass Mono", skewed (20.0f, 300.0f, 100.0f), 20.0f, "Hz", 0);

    // Clipper
    addB ("clipOn", "Clipper On", false);
    addF ("clipDrive",   "Drive",   linear (0.0f, 12.0f),   0.0f, "dB", 1);
    addF ("clipCeiling", "Ceiling", linear (-12.0f, 0.0f), -0.5f, "dB", 1);

    // Limiter
    addB ("limOn", "Limiter On", true);
    addF ("limGain",    "Gain",    linear (0.0f, 18.0f),             0.0f, "dB", 1);
    addF ("limCeiling", "Ceiling", linear (-6.0f, 0.0f),            -1.0f, "dBTP", 1);
    addF ("limRelease", "Release", skewed (10.0f, 1000.0f, 100.0f), 100.0f, "ms", 0);
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "limStyle", 1 }, "Style", juce::StringArray { "Clean", "Punch", "Loud" }, 0));
    addF ("limLink",    "Link",    linear (0.0f, 100.0f),            75.0f, "%", 0);

    // Output
    layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "dither", 1 }, "Dither", juce::StringArray { "Off", "16 bit", "24 bit" }, 0));
    addB ("bypass", "Bypass", false);

    return layout;
}

//==============================================================================
const std::vector<DeliveryTarget>& deliveryTargets()
{
    static const std::vector<DeliveryTarget> list {
        { "Spotify / YouTube / Tidal", -14.0f, -1.0f, "Normalised to -14 LUFS. Keep true peak below -1 dBTP." },
        { "Spotify loud master",        -9.0f, -2.0f, "Louder than -14 LUFS: Spotify advises true peak below -2 dBTP." },
        { "Apple Music",               -16.0f, -1.0f, "Sound Check plays at -16 LUFS. Keep true peak below -1 dBTP." },
        { "Deezer",                    -15.0f, -1.0f, "Observed normalisation around -15 LUFS." },
        { "Amazon Music",              -14.0f, -1.0f, "Observed normalisation around -14 LUFS." },
        { "AES TD1008 music",          -16.0f, -1.0f, "AES recommendation for track-normalised music streaming." },
        { "CD / Download",             -10.0f, -1.0f, "No normalisation. Loudness is a creative choice per genre." },
        { "Club / DJ",                  -7.0f, -1.0f, "Loud master for DJ playback. Not for normalised streaming." },
        { "Vinyl pre-master",          -15.0f, -3.0f, "Dynamic master with headroom for the cutting engineer." },
        { "Podcast (Apple)",           -16.0f, -1.0f, "Apple Podcasts: -16 LUFS +/-1, maximum -1 dBTP." },
        { "EBU R128 broadcast",        -23.0f, -1.0f, "Europe TV/radio: -23 LUFS +/-0.5 LU, maximum -1 dBTP." },
        { "ATSC A/85 (US TV)",         -24.0f, -2.0f, "US TV: -24 LKFS +/-2, true peak below -2 dBTP." },
    };
    return list;
}

const std::vector<Platform>& platforms()
{
    static const std::vector<Platform> list {
        { "Spotify",     -14.0f, true  },
        { "YouTube",     -14.0f, false },
        { "Apple Music", -16.0f, false },
        { "Tidal",       -14.0f, false },
        { "Deezer",      -15.0f, false },
        { "Amazon",      -14.0f, false },
    };
    return list;
}

//==============================================================================
const std::vector<Preset>& presets()
{
    static const std::vector<Preset> list {
        //======================================================================  Utility
        { "Utility", "Init",
          "Neutral starting point: flat EQ, gentle 1.5:1 glue and a -1 dBTP true-peak limiter.",
          -14.0f, -1.0f, 1.0f, 1.0f,
          { { "compRatio", 1.5f }, { "compAttack", 30 }, { "compRelease", 200 } }, {} },

        { "Utility", "Streaming Transparent",
          "Clean master for normalised streaming at -14 LUFS / -1 dBTP. Minimal colour, dynamics intact.",
          -14.0f, -1.0f, 1.0f, 0.8f,
          { { "eqLowCut", 20 }, { "compRatio", 1.5f }, { "compAttack", 30 }, { "compRelease", 250 }, { "limRelease", 150 } }, {} },

        { "Utility", "Loud Competitive",
          "Dense modern master around -9 LUFS. Ceiling -2 dBTP, as Spotify advises for masters louder than -14 LUFS.",
          -9.0f, -2.0f, 2.0f, 1.5f,
          { { "eqLowCut", 25 }, { "compRatio", 2 }, { "compAttack", 25 }, { "compRelease", 150 },
            { "mbOn", 1 }, { "mbRatio", 2 }, { "clipOn", 1 }, { "clipDrive", 1.5f }, { "clipCeiling", -1 }, { "limRelease", 60 } }, {} },

        { "Utility", "Vinyl Pre-master",
          "Dynamic master with -3 dBTP headroom for the cutting engineer. Tames sub-lows and top end; ask your cutter about bass mono.",
          -15.0f, -3.0f, 1.0f, 1.0f,
          { { "eqLowCut", 25 }, { "eqHighFreq", 12000 }, { "eqHighGain", -1 }, { "mbOn", 1 }, { "mbXHigh", 6000 }, { "mbRatio", 2 },
            { "compRatio", 1.5f }, { "compAttack", 40 }, { "compRelease", 250 }, { "stBassMono", 100 }, { "limRelease", 200 } }, {} },

        { "Utility", "Club / DJ",
          "Loud club master for DJ sets (not normalised playback). Mono low end below 150 Hz.",
          -7.0f, -1.0f, 2.0f, 1.5f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 55 }, { "eqLowGain", 1 }, { "compRatio", 2 }, { "compAttack", 15 }, { "compRelease", 100 },
            { "mbOn", 1 }, { "clipOn", 1 }, { "clipDrive", 3 }, { "clipCeiling", -1 }, { "stBassMono", 150 }, { "limRelease", 40 } }, {} },

        //======================================================================  Pop & Urban
        { "Pop & Urban", "Pop - Bright & Wide",
          "Modern pop: tight lows, a little air and width. Around -9 LUFS, -2 dBTP.",
          -9.0f, -2.0f, 1.5f, 1.0f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 80 }, { "eqLowGain", 1 }, { "eqMidFreq", 300 }, { "eqMidGain", -1 }, { "eqMidQ", 1 },
            { "eqHighFreq", 10000 }, { "eqHighGain", 1.5f }, { "compRatio", 2 }, { "compAttack", 30 }, { "compRelease", 150 },
            { "mbOn", 1 }, { "stWidth", 110 }, { "stBassMono", 120 }, { "clipOn", 1 }, { "clipDrive", 1.5f }, { "clipCeiling", -1 },
            { "limRelease", 80 } }, {} },

        { "Pop & Urban", "Hip-Hop / Trap",
          "Weighty 808s with slow attack for kick punch, gentle saturation and mono low end. Around -8 LUFS.",
          -8.0f, -2.0f, 1.5f, 1.5f,
          { { "eqLowCut", 22 }, { "eqLowFreq", 60 }, { "eqLowGain", 1.5f }, { "eqMidFreq", 250 }, { "eqMidGain", -1 }, { "eqMidQ", 0.9f },
            { "eqHighFreq", 12000 }, { "eqHighGain", 1 }, { "compRatio", 2 }, { "compAttack", 40 }, { "compRelease", 120 },
            { "mbOn", 1 }, { "mbXLow", 120 }, { "satOn", 1 }, { "satDrive", 3 }, { "satWarmth", 30 }, { "satMix", 20 },
            { "stBassMono", 120 }, { "clipOn", 1 }, { "clipDrive", 2 }, { "clipCeiling", -1 }, { "limRelease", 50 } }, {} },

        { "Pop & Urban", "R&B / Soul",
          "Smooth and warm: slow compression, tape warmth, soft top end. Around -10 LUFS.",
          -10.0f, -2.0f, 1.2f, 0.8f,
          { { "eqLowFreq", 90 }, { "eqLowGain", 1 }, { "eqMidFreq", 350 }, { "eqMidGain", -0.8f }, { "eqHighFreq", 12000 }, { "eqHighGain", 1 },
            { "compRatio", 1.5f }, { "compAttack", 40 }, { "compRelease", 300 }, { "satOn", 1 }, { "satDrive", 4 }, { "satWarmth", 50 },
            { "satMix", 30 }, { "stWidth", 105 }, { "stBassMono", 100 }, { "limRelease", 100 } }, {} },

        { "Pop & Urban", "Latin / Reggaeton",
          "Big dembow low end and crisp highs, controlled with multiband. Around -8 LUFS.",
          -8.0f, -2.0f, 1.5f, 1.2f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 70 }, { "eqLowGain", 1.5f }, { "eqMidFreq", 300 }, { "eqMidGain", -1 },
            { "eqHighFreq", 10000 }, { "eqHighGain", 1.5f }, { "compRatio", 2 }, { "compAttack", 20 }, { "compRelease", 100 },
            { "mbOn", 1 }, { "clipOn", 1 }, { "clipDrive", 2 }, { "clipCeiling", -1 }, { "stBassMono", 120 }, { "limRelease", 50 } }, {} },

        //======================================================================  Electronic
        { "Electronic", "EDM / Festival",
          "Maximum energy: punchy transients, clipped peaks, wide top and mono sub. Around -7 LUFS.",
          -7.0f, -2.0f, 2.0f, 1.5f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 50 }, { "eqLowGain", 1 }, { "eqMidFreq", 400 }, { "eqMidGain", -1 },
            { "eqHighFreq", 12000 }, { "eqHighGain", 2 }, { "compRatio", 2 }, { "compAttack", 10 }, { "compRelease", 80 },
            { "mbOn", 1 }, { "clipOn", 1 }, { "clipDrive", 3 }, { "clipCeiling", -1 }, { "stWidth", 115 }, { "stBassMono", 150 },
            { "limRelease", 40 }, { "mPunch", 15 } }, {} },

        { "Electronic", "House / Deep House",
          "Groove-friendly glue, a touch of warmth and a clean, mono sub. Around -8 LUFS.",
          -8.0f, -2.0f, 1.2f, 1.0f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 60 }, { "eqLowGain", 1 }, { "eqHighFreq", 11000 }, { "eqHighGain", 1 },
            { "compRatio", 1.5f }, { "compAttack", 30 }, { "compRelease", 120 }, { "mbOn", 1 },
            { "satOn", 1 }, { "satDrive", 3 }, { "satWarmth", 20 }, { "satMix", 20 }, { "stBassMono", 120 },
            { "clipOn", 1 }, { "clipDrive", 2 }, { "clipCeiling", -1 }, { "limRelease", 60 } }, {} },

        { "Electronic", "Techno",
          "Driving kick, tamed low-mids, clipped transients and extra punch. Around -8 LUFS.",
          -8.0f, -2.0f, 1.5f, 1.2f,
          { { "eqLowCut", 25 }, { "eqMidFreq", 400 }, { "eqMidGain", -1 }, { "eqMidQ", 0.8f }, { "eqHighFreq", 10000 }, { "eqHighGain", 0.5f },
            { "compRatio", 2 }, { "compAttack", 20 }, { "compRelease", 100 }, { "clipOn", 1 }, { "clipDrive", 3 }, { "clipCeiling", -1 },
            { "stWidth", 105 }, { "stBassMono", 150 }, { "limRelease", 50 }, { "mPunch", 25 } }, {} },

        { "Electronic", "Drum & Bass",
          "Fast, tight dynamics with controlled sub and bright breaks. Around -7 LUFS.",
          -7.0f, -2.0f, 1.8f, 1.5f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 50 }, { "eqLowGain", 1 }, { "eqHighFreq", 10000 }, { "eqHighGain", 1.5f },
            { "compRatio", 2 }, { "compAttack", 15 }, { "compRelease", 80 }, { "mbOn", 1 }, { "mbXLow", 120 },
            { "clipOn", 1 }, { "clipDrive", 3 }, { "clipCeiling", -1 }, { "stBassMono", 140 }, { "limRelease", 40 } }, {} },

        { "Electronic", "Synthwave / Retro",
          "Analogue warmth, wide synths and a little plate-like space. Around -10 LUFS.",
          -10.0f, -2.0f, 1.5f, 1.0f,
          { { "eqLowFreq", 90 }, { "eqLowGain", 1 }, { "eqHighFreq", 9000 }, { "eqHighGain", 1 },
            { "compRatio", 2 }, { "compAttack", 30 }, { "compRelease", 200 }, { "satOn", 1 }, { "satDrive", 5 }, { "satWarmth", 40 }, { "satMix", 35 },
            { "rvOn", 1 }, { "rvMix", 4 }, { "rvSize", 60 }, { "rvDecay", 1.4f }, { "rvPreDelay", 25 },
            { "stWidth", 115 }, { "stBassMono", 120 }, { "limRelease", 100 } }, {} },

        { "Electronic", "Lo-Fi / Chill",
          "Soft top, tape warmth and relaxed dynamics. Around -12 LUFS.",
          -12.0f, -2.0f, 1.5f, 1.0f,
          { { "eqLowCut", 30 }, { "eqHighFreq", 9000 }, { "eqHighGain", -1.5f }, { "compRatio", 2 }, { "compAttack", 30 }, { "compRelease", 300 },
            { "satOn", 1 }, { "satDrive", 6 }, { "satWarmth", 60 }, { "satMix", 45 }, { "stWidth", 95 }, { "limRelease", 150 },
            { "mTone", -20 } }, {} },

        //======================================================================  Rock & Band
        { "Rock & Band", "Rock",
          "Glued drums and guitars, less mud, a bit of bite. Around -9 LUFS.",
          -9.0f, -2.0f, 2.0f, 1.2f,
          { { "eqLowCut", 30 }, { "eqLowFreq", 80 }, { "eqLowGain", 0.5f }, { "eqMidFreq", 250 }, { "eqMidGain", -1 }, { "eqMidQ", 0.8f },
            { "eqHighFreq", 8000 }, { "eqHighGain", 1 }, { "compRatio", 2 }, { "compAttack", 30 }, { "compRelease", 200 },
            { "mbOn", 1 }, { "mbXHigh", 5000 }, { "satOn", 1 }, { "satDrive", 3 }, { "satWarmth", 30 }, { "satMix", 20 },
            { "stWidth", 105 }, { "clipOn", 1 }, { "clipDrive", 1.5f }, { "clipCeiling", -1 }, { "limRelease", 80 } }, {} },

        { "Rock & Band", "Metal",
          "Tight low end, scooped low-mids and high-band control for harsh guitars and cymbals. Around -8 LUFS.",
          -8.0f, -2.0f, 1.8f, 1.5f,
          { { "eqLowCut", 35 }, { "eqLowFreq", 90 }, { "eqLowGain", 0.5f }, { "eqMidFreq", 400 }, { "eqMidGain", -1.5f }, { "eqMidQ", 1.2f },
            { "eqHighFreq", 10000 }, { "eqHighGain", 0.5f }, { "compRatio", 2 }, { "compAttack", 20 }, { "compRelease", 120 },
            { "mbOn", 1 }, { "mbXHigh", 4000 }, { "clipOn", 1 }, { "clipDrive", 2 }, { "clipCeiling", -1 }, { "limRelease", 60 } }, {} },

        { "Rock & Band", "Indie / Alternative",
          "Gentle, characterful glue with warmth; keeps the band's dynamics. Around -10 LUFS.",
          -10.0f, -2.0f, 1.2f, 0.8f,
          { { "eqMidFreq", 300 }, { "eqMidGain", -0.5f }, { "eqHighFreq", 12000 }, { "eqHighGain", 1 },
            { "compRatio", 1.5f }, { "compAttack", 40 }, { "compRelease", 250 }, { "satOn", 1 }, { "satDrive", 4 }, { "satWarmth", 40 },
            { "satMix", 25 }, { "stWidth", 105 }, { "limRelease", 120 } }, {} },

        { "Rock & Band", "Country / Americana",
          "Clear vocals and acoustic sparkle with natural dynamics. Around -10 LUFS.",
          -10.0f, -2.0f, 1.2f, 0.8f,
          { { "eqLowCut", 30 }, { "eqMidFreq", 250 }, { "eqMidGain", -0.8f }, { "eqHighFreq", 10000 }, { "eqHighGain", 1.5f },
            { "compRatio", 1.5f }, { "compAttack", 30 }, { "compRelease", 250 }, { "stWidth", 105 }, { "limRelease", 120 } }, {} },

        //======================================================================  Acoustic & Jazz
        { "Acoustic & Jazz", "Acoustic / Singer-Songwriter",
          "Natural and open: light glue, less boxiness, a little air. -14 LUFS keeps the dynamics.",
          -14.0f, -1.0f, 1.0f, 0.6f,
          { { "eqLowCut", 30 }, { "eqMidFreq", 250 }, { "eqMidGain", -1 }, { "eqMidQ", 0.8f }, { "eqHighFreq", 12000 }, { "eqHighGain", 1 },
            { "compRatio", 1.5f }, { "compAttack", 50 }, { "compRelease", 300 }, { "limRelease", 200 } }, {} },

        { "Acoustic & Jazz", "Jazz",
          "Very light touch: 1.3:1 compression and a hint of air. -16 LUFS (AES TD1008).",
          -16.0f, -1.0f, 0.7f, 0.5f,
          { { "eqLowCut", 20 }, { "eqHighFreq", 14000 }, { "eqHighGain", 0.5f }, { "compRatio", 1.3f }, { "compAttack", 60 },
            { "compRelease", 400 }, { "limRelease", 250 } }, {} },

        { "Acoustic & Jazz", "Classical / Orchestral",
          "No compression: the limiter only catches stray peaks. -18 LUFS preserves the full dynamic range.",
          -18.0f, -1.0f, 0.0f, 0.0f,
          { { "compOn", 0 }, { "eqLowCut", 18 }, { "limRelease", 300 } }, {} },

        //======================================================================  Cinematic & Ambient
        { "Cinematic & Ambient", "Cinematic / Trailer",
          "Big and wide with a short hall glow and controlled lows. Around -11 LUFS.",
          -11.0f, -2.0f, 1.8f, 1.2f,
          { { "eqLowCut", 25 }, { "eqLowFreq", 60 }, { "eqLowGain", 1 }, { "eqHighFreq", 10000 }, { "eqHighGain", 1 },
            { "compRatio", 2 }, { "compAttack", 30 }, { "compRelease", 200 }, { "mbOn", 1 },
            { "rvOn", 1 }, { "rvMix", 5 }, { "rvSize", 70 }, { "rvDecay", 1.8f }, { "rvPreDelay", 25 }, { "rvLowCut", 300 }, { "rvHighCut", 7000 },
            { "stWidth", 115 }, { "stBassMono", 120 }, { "clipOn", 1 }, { "clipDrive", 1.5f }, { "clipCeiling", -1 }, { "limRelease", 100 } }, {} },

        { "Cinematic & Ambient", "Ambient / Downtempo",
          "Spacious and gentle: soft glue, wide image and a lush tail. -16 LUFS.",
          -16.0f, -1.0f, 0.8f, 0.5f,
          { { "eqLowCut", 25 }, { "eqHighFreq", 12000 }, { "eqHighGain", 1 }, { "compRatio", 1.5f }, { "compAttack", 50 }, { "compRelease", 400 },
            { "rvOn", 1 }, { "rvMix", 8 }, { "rvSize", 80 }, { "rvDecay", 2.5f }, { "rvPreDelay", 30 }, { "rvHighCut", 6500 },
            { "stWidth", 120 }, { "stBassMono", 100 }, { "limRelease", 200 } }, {} },

        //======================================================================  Voice & Broadcast
        { "Voice & Broadcast", "Podcast / Voice",
          "Clean, present speech: gentle noise expander, 80 Hz low cut, presence lift, 3:1 levelling. -16 LUFS (Apple Podcasts).",
          -16.0f, -1.0f, 3.0f, 1.5f,
          { { "gtOn", 1 }, { "gtRange", 10 }, { "gtRatio", 2 }, { "gtAttack", 2 }, { "gtHold", 80 }, { "gtRelease", 200 },
            { "eqLowCut", 80 }, { "eqLowFreq", 200 }, { "eqLowGain", -1 }, { "eqMidFreq", 3000 }, { "eqMidGain", 1.5f }, { "eqMidQ", 1 },
            { "eqHighFreq", 10000 }, { "eqHighGain", 1 }, { "compRatio", 3 }, { "compAttack", 10 }, { "compRelease", 120 },
            { "mbOn", 1 }, { "mbXHigh", 6000 }, { "mbRatio", 3 }, { "stWidth", 100 }, { "limRelease", 100 } }, {} },

        { "Voice & Broadcast", "Broadcast EBU R128",
          "European TV/radio delivery: -23 LUFS +/-0.5 LU with true peak at or below -1 dBTP.",
          -23.0f, -1.0f, 1.5f, 1.0f,
          { { "compRatio", 2 }, { "compAttack", 20 }, { "compRelease", 200 }, { "limRelease", 150 } }, {} },

        { "Voice & Broadcast", "Broadcast ATSC A/85",
          "US TV delivery: -24 LKFS with true peak below -2 dBTP.",
          -24.0f, -2.0f, 1.5f, 1.0f,
          { { "compRatio", 2 }, { "compAttack", 20 }, { "compRelease", 200 }, { "limRelease", 150 } }, {} },
    };

    return list;
}

juce::StringArray presetCategories()
{
    juce::StringArray cats;
    for (const auto& p : presets())
        cats.addIfNotAlreadyThere (p.category);
    return cats;
}

} // namespace om
