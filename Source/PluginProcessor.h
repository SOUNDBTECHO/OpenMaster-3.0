#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>

#include "DSP.h"
#include "Params.h"

// Every automatable parameter, used to cache raw-value pointers.
#define OM_PARAM_LIST(X) \
    X(inGain) X(outGain) X(lvlMatch) X(tgtLufs) \
    X(mTone) X(mPunch) X(mGlue) X(mWidth) \
    X(gtOn) X(gtThresh) X(gtRange) X(gtRatio) X(gtAttack) X(gtHold) X(gtRelease) \
    X(eqOn) X(eqLowCut) X(eqLowFreq) X(eqLowGain) X(eqMidFreq) X(eqMidGain) X(eqMidQ) X(eqHighFreq) X(eqHighGain) \
    X(compOn) X(compThresh) X(compRatio) X(compAttack) X(compRelease) X(compScHpf) X(compMakeup) X(compMix) \
    X(mbOn) X(mbXLow) X(mbXHigh) X(mbThrLow) X(mbThrMid) X(mbThrHigh) X(mbRatio) X(mbAttack) X(mbRelease) \
    X(satOn) X(satDrive) X(satWarmth) X(satMix) \
    X(rvOn) X(rvMix) X(rvSize) X(rvDecay) X(rvPreDelay) X(rvLowCut) X(rvHighCut) X(rvWidth) \
    X(stOn) X(stWidth) X(stBassMono) \
    X(clipOn) X(clipDrive) X(clipCeiling) \
    X(limOn) X(limGain) X(limCeiling) X(limRelease)

struct CandidateStats
{
    bool valid = false;
    float lufsI = -100.0f, plr = 0.0f, lra = 0.0f, width = 0.0f, truePeak = -100.0f;
};

class OpenMasterProcessor : public juce::AudioProcessor,
                            private juce::Timer
{
public:
    OpenMasterProcessor();
    ~OpenMasterProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "OpenMaster"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 4.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================
    juce::AudioProcessorValueTreeState apvts;

    void setParameterValue (const juce::String& id, float value);
    float getParameterValue (const juce::String& id) const;

    // Module order (lock-free, read by the audio thread every block)
    om::Order getOrder() const noexcept { return order.load(); }
    void setOrder (om::Order packed);
    void moveModule (int module, int delta);
    void moveModuleTo (int module, int position);

    // Presets and delivery targets
    void applyPreset (int index);
    int getCurrentPreset() const noexcept { return currentPreset; }
    void applyDeliveryTarget (int index);

    // Versions A-F (message thread)
    static constexpr int numSlots = 6;
    int getActiveSlot() const noexcept { return activeSlot; }
    bool isSlotUsed (int slot) const;
    void switchToSlot (int slot);
    void clearSlot (int slot);
    std::array<CandidateStats, numSlots> slotStats;

    juce::ValueTree captureChain();
    void applyChain (const juce::ValueTree& chain);

    // Learn: listens to the music and sets thresholds and loudness for the target
    enum class LearnState { idle, listening, done };
    void startLearn();
    void cancelLearn();
    LearnState getLearnState() const noexcept { return learnState; }
    float getLearnProgress() const noexcept { return learnProgress; }
    juce::String getLearnMessage() const { return learnMessage; }
    /** Advances Learn (normally driven by an internal 10 Hz timer). */
    void learnTick();

    // Metering, written by the audio thread and read by the editor
    struct Meters
    {
        std::atomic<float> momentary { -100.0f }, shortTerm { -100.0f }, integrated { -100.0f }, lra { 0.0f };
        std::atomic<float> truePeak { -100.0f }, plr { 0.0f }, width { 0.0f }, correlation { 1.0f };
        std::atomic<float> inShortTerm { -100.0f }, inPeakL { -100.0f }, inPeakR { -100.0f }, outPeakL { -100.0f }, outPeakR { -100.0f };
        std::atomic<float> limiterGr { 0.0f }, compGr { 0.0f }, gateGr { 0.0f }, levelMatchDb { 0.0f };
        std::array<std::atomic<float>, 3> mbGr { };
    } meters;

    om::AnalyserFeed analyserIn, analyserOut;

    void requestStatsReset();

private:
    void timerCallback() override;

    struct RawParams
    {
#define OM_DECLARE(name) std::atomic<float>* name = nullptr;
        OM_PARAM_LIST (OM_DECLARE)
#undef OM_DECLARE
    } raw;

    struct Current
    {
        bool gtOn = false, eqOn = true, compOn = true, mbOn = false, satOn = false, rvOn = false, stOn = true, clipOn = false, limOn = true;
        bool lvlMatch = false, lowCutActive = false;
        float tone = 0, punch = 0, glue = 0, widthMacro = 0;
        float compThresh = -18, compRatio = 2, compMakeup = 0, compMix = 1;
        float mbThr[3] { -20, -20, -20 }, mbRatio = 2;
        float satDrive = 4, satWarmth = 0, satMix = 0.5f;
        float rvMix = 0.06f;
        float bassMono = 20;
        float clipDrive = 0, clipCeiling = -0.5f;
        float limGain = 0;
    } cur;

    void updateParameters();
    void processChunk (float* const* ch, int numCh, int n);
    void processTilt (float* const* ch, int numCh, int n);
    void processGate (float* const* ch, int numCh, int n);
    void processEq (float* const* ch, int numCh, int n);
    void processComp (float* const* ch, int numCh, int n);
    void processMultiband (float* const* ch, int numCh, int n);
    void processSaturation (float* const* ch, int numCh, int n);
    void processStereo (float* const* ch, int numCh, int n);
    void processClipper (float* const* ch, int numCh, int n);
    void resetStatsNow();
    void publishMeters();
    void finishLearnWindow();
    void applyLearnWindow();

    double sr = 44100.0;
    int maxBlock = 512;

    std::atomic<om::Order> order { om::defaultOrder() };
    std::atomic<bool> resetRequested { false };

    juce::SmoothedValue<float> inGainSm, outGainSm, widthSm;

    // Macros
    using Filter = juce::dsp::IIR::Filter<float>;
    std::array<om::FirstOrderShelf, 2> tiltLow, tiltHigh;
    float tiltCache = -1000.0f;
    om::TransientShaper punch;

    // Modules
    om::Expander gate;
    std::array<Filter, 2> eqLowCut, eqLow, eqMid, eqHigh;
    std::array<float, 8> eqCache {};
    om::GainComputer comp;
    om::RmsDetector compDetector;
    std::array<Filter, 2> compScFilter;
    float compScCache = -1.0f;
    std::array<om::GainComputer, 3> mbComp;
    std::array<om::RmsDetector, 3> mbDetector;
    juce::dsp::LinkwitzRileyFilter<float> mbSplitLow, mbSplitHigh, mbAllpass;
    float mbXLowCache = -1.0f, mbXHighCache = -1.0f;
    std::unique_ptr<juce::dsp::Oversampling<float>> satOs, clipOs;
    std::array<om::DcBlocker, 2> satDc;
    std::array<Filter, 2> satPre, satPost;
    std::array<double, 2> satPrevIn {};
    om::FdnReverb reverb;
    juce::dsp::LinkwitzRileyFilter<float> sideHighpass;
    float sideHpCache = -1.0f;
    om::LookaheadLimiter limiter;

    // Metering
    om::LoudnessMeter inMeter, outMeter;
    om::TruePeakMeter truePeak;
    double sumMM = 0, sumSS = 0, liveLL = 0, liveRR = 0, liveLR = 0;
    float levelMatchDb = 0.0f;
    float blockInPeak[2] {}, blockOutPeak[2] {};
    float compGrBlock = 0.0f, gateGrBlock = 0.0f, mbGrBlock[3] {};
    std::vector<float> monoScratch;
    float chunkLoudness = -100.0f; // raw input level of the current chunk, dBFS RMS

    // Learn (audio-thread side)
    struct LearnAccumulator
    {
        om::LoudnessMeter windowIn, windowOut, songIn;
        juce::int64 samples = 0, windowLength = 0;
        double compSum = 0.0, mbSum[3] {};
        int compCount = 0, mbCount = 0;
    };
    std::unique_ptr<LearnAccumulator> learnAcc;
    std::atomic<bool> learnRunning { false }, learnResetRequested { false }, learnWindowReady { false };
    struct LearnResult
    {
        std::atomic<float> windowIn { -100 }, windowOut { -100 }, songIn { -100 }, compGr { 0 };
        std::array<std::atomic<float>, 3> mbGr {};
    } learnResult;

    // Learn (message-thread side)
    LearnState learnState = LearnState::idle;
    float learnProgress = 0.0f;
    juce::String learnMessage;
    int learnIteration = 0, learnIdleTicks = 0;
    float learnPrevGain = 0.0f, learnPrevTransfer = 0.0f, learnSlope = 1.0f;
    static constexpr int learnMaxIterations = 8;

    // Presets & versions
    int currentPreset = -1;
    mutable juce::CriticalSection slotLock;
    std::array<juce::ValueTree, numSlots> slots;
    int activeSlot = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OpenMasterProcessor)
};
