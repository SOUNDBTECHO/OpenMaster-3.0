#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace om;

namespace
{
    using ArrayCoefs = juce::dsp::IIR::ArrayCoefficients<float>;

    juce::dsp::IIR::Coefficients<float>::Ptr unityCoefficients()
    {
        return new juce::dsp::IIR::Coefficients<float> (1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
    }
}

//==============================================================================
OpenMasterProcessor::OpenMasterProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", om::createLayout()),
      learnAcc (std::make_unique<LearnAccumulator>())
{
#define OM_BIND(name) raw.name = apvts.getRawParameterValue (#name); jassert (raw.name != nullptr);
    OM_PARAM_LIST (OM_BIND)
#undef OM_BIND

    for (auto* filters : { &eqLowCut, &eqLow, &eqMid, &eqHigh, &compScFilter, &satPre, &satPost })
        for (auto& f : *filters)
            f.coefficients = unityCoefficients();

    slots[0] = captureChain();
    learnMessage = "Press Learn and play the loudest part of the song.";
}

OpenMasterProcessor::~OpenMasterProcessor()
{
    stopTimer();
}

bool OpenMasterProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

void OpenMasterProcessor::setParameterValue (const juce::String& id, float value)
{
    if (auto* p = apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

float OpenMasterProcessor::getParameterValue (const juce::String& id) const
{
    if (auto* v = apvts.getRawParameterValue (id))
        return v->load();
    return 0.0f;
}

//==============================================================================
void OpenMasterProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    sr = sampleRate;
    maxBlock = juce::jmax (64, samplesPerBlock);

    const juce::dsp::ProcessSpec stereoSpec { sr, (juce::uint32) maxBlock, 2 };
    const juce::dsp::ProcessSpec monoSpec   { sr, (juce::uint32) maxBlock, 1 };

    inGainSm.reset (sr, 0.05);
    outGainSm.reset (sr, 0.05);
    widthSm.reset (sr, 0.05);
    inGainSm.setCurrentAndTargetValue (dbToGain (raw.inGain->load()));
    outGainSm.setCurrentAndTargetValue (dbToGain (raw.outGain->load()));
    widthSm.setCurrentAndTargetValue (raw.stWidth->load() * 0.01f);

    for (auto* filters : { &eqLowCut, &eqLow, &eqMid, &eqHigh, &compScFilter, &satPre, &satPost })
        for (auto& f : *filters)
            f.reset();
    for (auto* shelves : { &tiltLow, &tiltHigh })
        for (auto& f : *shelves)
            f.reset();
    eqCache.fill (std::numeric_limits<float>::quiet_NaN());
    tiltCache = -1000.0f;
    compScCache = -1.0f;
    satPrevIn.fill (0.0);

    // Saturation emphasis: highs are lowered before the curve and restored after it,
    // so the saturation works mostly on lows and mids and the top end stays clean.
    {
        const auto pre  = ArrayCoefs::makeHighShelf (sr, juce::jmin (3000.0f, (float) sr * 0.45f), 0.7071f, dbToGain (-5.0f));
        const auto post = ArrayCoefs::makeHighShelf (sr, juce::jmin (3000.0f, (float) sr * 0.45f), 0.7071f, dbToGain (5.0f));
        for (size_t c = 0; c < 2; ++c)
        {
            *satPre[c].coefficients = pre;
            *satPost[c].coefficients = post;
        }
    }

    punch.prepare (sr, 2);
    compDetector.prepare (sr, 10.0f);
    for (auto& d : mbDetector)
        d.prepare (sr, 6.0f);
    gate.prepare (sr);
    comp.prepare (sr);
    for (auto& c : mbComp)
        c.prepare (sr);

    mbSplitLow.prepare (stereoSpec);
    mbSplitHigh.prepare (stereoSpec);
    mbAllpass.prepare (stereoSpec);
    mbAllpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
    mbXLowCache = mbXHighCache = -1.0f;

    // 4x linear-phase oversampling for the non-linear stages (low aliasing, no phase smear)
    satOs = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    clipOs = std::make_unique<juce::dsp::Oversampling<float>> (2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
    satOs->initProcessing ((size_t) maxBlock);
    clipOs->initProcessing ((size_t) maxBlock);
    for (auto& d : satDc)
        d.prepare (sr);

    reverb.prepare (sr, maxBlock);

    sideHighpass.prepare (monoSpec);
    sideHighpass.setType (juce::dsp::LinkwitzRileyFilterType::highpass);
    sideHpCache = -1.0f;

    limiter.prepare (sr, 2);

    inMeter.prepare (sr);
    outMeter.prepare (sr);
    truePeak.prepare (maxBlock);
    learnAcc->windowIn.prepare (sr);
    learnAcc->windowOut.prepare (sr);
    learnAcc->songIn.prepare (sr);
    sumMM = sumSS = liveLL = liveRR = liveLR = 0.0;
    levelMatchDb = 0.0f;
    monoScratch.assign ((size_t) maxBlock, 0.0f);

    const auto osLatency = satOs->getLatencyInSamples() + clipOs->getLatencyInSamples();
    setLatencySamples ((int) std::round (osLatency) + limiter.getLatency() + punch.getLatency());

    updateParameters();
}

//==============================================================================
void OpenMasterProcessor::updateParameters()
{
    auto on = [] (std::atomic<float>* p) { return p->load() >= 0.5f; };

    cur.gtOn = on (raw.gtOn);
    cur.eqOn = on (raw.eqOn);
    cur.compOn = on (raw.compOn);
    cur.mbOn = on (raw.mbOn);
    cur.satOn = on (raw.satOn);
    cur.rvOn = on (raw.rvOn);
    cur.stOn = on (raw.stOn);
    cur.clipOn = on (raw.clipOn);
    cur.limOn = on (raw.limOn);
    cur.lvlMatch = on (raw.lvlMatch);

    cur.tone = raw.mTone->load() * 0.01f;
    cur.punch = raw.mPunch->load() * 0.01f;
    cur.glue = raw.mGlue->load() * 0.01f;
    cur.widthMacro = raw.mWidth->load() * 0.01f;

    inGainSm.setTargetValue (dbToGain (raw.inGain->load()));
    outGainSm.setTargetValue (dbToGain (raw.outGain->load()));
    const float baseWidth = cur.stOn ? raw.stWidth->load() * 0.01f : 1.0f;
    widthSm.setTargetValue (baseWidth * (1.0f + 0.5f * cur.widthMacro));

    const float nyq = (float) sr * 0.45f;

    // Tone macro: first-order tilt EQ pivoting at 700 Hz, up to +/-3 dB at the extremes
    if (! juce::exactlyEqual (cur.tone, tiltCache))
    {
        tiltCache = cur.tone;
        const float tiltDb = 3.0f * cur.tone;
        for (size_t c = 0; c < 2; ++c)
        {
            tiltLow[c].setup (sr, om::FirstOrderShelf::Type::low, 700.0f, -tiltDb);
            tiltHigh[c].setup (sr, om::FirstOrderShelf::Type::high, 700.0f, tiltDb);
        }
    }

    gate.setParameters (raw.gtThresh->load(), raw.gtRange->load(), raw.gtRatio->load(),
                        raw.gtAttack->load(), raw.gtHold->load(), raw.gtRelease->load());

    // Equaliser coefficients, recalculated only when something changed
    const std::array<float, 8> eq {
        raw.eqLowCut->load(), raw.eqLowFreq->load(), raw.eqLowGain->load(), raw.eqMidFreq->load(),
        raw.eqMidGain->load(), raw.eqMidQ->load(), raw.eqHighFreq->load(), raw.eqHighGain->load()
    };

    if (eq != eqCache)
    {
        eqCache = eq;
        cur.lowCutActive = eq[0] > 10.5f;

        const auto lc = ArrayCoefs::makeHighPass (sr, juce::jmin (eq[0], nyq), 0.7071f);
        const auto ls = ArrayCoefs::makeLowShelf (sr, juce::jmin (eq[1], nyq), 0.7071f, dbToGain (eq[2]));
        const auto pk = ArrayCoefs::makePeakFilter (sr, juce::jmin (eq[3], nyq), eq[5], dbToGain (eq[4]));
        const auto hs = ArrayCoefs::makeHighShelf (sr, juce::jmin (eq[6], nyq), 0.7071f, dbToGain (eq[7]));

        for (size_t c = 0; c < 2; ++c)
        {
            *eqLowCut[c].coefficients = lc;
            *eqLow[c].coefficients = ls;
            *eqMid[c].coefficients = pk;
            *eqHigh[c].coefficients = hs;
        }
    }

    // Compressor (Glue macro lowers the threshold and raises the ratio)
    cur.compThresh = raw.compThresh->load() - 10.0f * cur.glue;
    cur.compRatio = raw.compRatio->load() + 1.0f * cur.glue;
    cur.compMakeup = raw.compMakeup->load();
    cur.compMix = raw.compMix->load() * 0.01f;
    comp.setTimes (raw.compAttack->load(), raw.compRelease->load());
    if (const float sc = raw.compScHpf->load(); ! juce::exactlyEqual (sc, compScCache))
    {
        compScCache = sc;
        const auto hp = ArrayCoefs::makeHighPass (sr, juce::jmin (sc, nyq), 0.7071f);
        for (auto& f : compScFilter)
            *f.coefficients = hp;
    }

    // Multiband
    const float xLow = juce::jmin (raw.mbXLow->load(), nyq);
    const float xHigh = juce::jlimit (xLow * 1.5f, nyq, raw.mbXHigh->load());
    if (! juce::exactlyEqual (xLow, mbXLowCache))
    {
        mbXLowCache = xLow;
        mbSplitLow.setCutoffFrequency (xLow);
    }
    if (! juce::exactlyEqual (xHigh, mbXHighCache))
    {
        mbXHighCache = xHigh;
        mbSplitHigh.setCutoffFrequency (xHigh);
        mbAllpass.setCutoffFrequency (xHigh);
    }
    cur.mbThr[0] = raw.mbThrLow->load();
    cur.mbThr[1] = raw.mbThrMid->load();
    cur.mbThr[2] = raw.mbThrHigh->load();
    cur.mbRatio = raw.mbRatio->load();
    for (auto& c : mbComp)
        c.setTimes (raw.mbAttack->load(), raw.mbRelease->load());

    // Saturation
    cur.satDrive = raw.satDrive->load();
    cur.satWarmth = raw.satWarmth->load() * 0.01f;
    cur.satMix = raw.satMix->load() * 0.01f;

    // Reverb
    cur.rvMix = raw.rvMix->load() * 0.01f;
    reverb.setParameters (raw.rvSize->load() * 0.01f, raw.rvDecay->load(), raw.rvPreDelay->load(),
                          raw.rvLowCut->load(), raw.rvHighCut->load(), raw.rvWidth->load() * 0.01f);

    // Stereo
    cur.bassMono = raw.stBassMono->load();
    if (cur.bassMono > 20.5f && ! juce::exactlyEqual (cur.bassMono, sideHpCache))
    {
        sideHpCache = cur.bassMono;
        sideHighpass.setCutoffFrequency (juce::jmin (cur.bassMono, nyq));
    }

    // Clipper & limiter
    cur.clipDrive = raw.clipDrive->load();
    cur.clipCeiling = raw.clipCeiling->load();
    cur.limGain = raw.limGain->load();
    limiter.setParameters (raw.limCeiling->load(), raw.limRelease->load(), cur.limGain);
}

//==============================================================================
void OpenMasterProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn = getTotalNumInputChannels();
    const int numOut = getTotalNumOutputChannels();
    for (int c = numIn; c < numOut; ++c)
        buffer.clear (c, 0, buffer.getNumSamples());

    const int numCh = juce::jmin (2, numOut, buffer.getNumChannels());
    if (numCh == 0 || satOs == nullptr)
        return;

    if (resetRequested.exchange (false))
        resetStatsNow();

    if (learnResetRequested.exchange (false))
    {
        auto& a = *learnAcc;
        a.windowIn.reset();
        a.windowOut.reset();
        a.songIn.reset();
        a.samples = 0;
        a.windowLength = (juce::int64) (sr * 4.0);
        a.compSum = 0.0;
        a.compCount = a.mbCount = 0;
        for (auto& m : a.mbSum) m = 0.0;
        learnRunning = true;
    }

    updateParameters();

    blockInPeak[0] = blockInPeak[1] = blockOutPeak[0] = blockOutPeak[1] = 0.0f;
    compGrBlock = gateGrBlock = 0.0f;
    for (auto& g : mbGrBlock) g = 0.0f;

    const int n = buffer.getNumSamples();
    for (int start = 0; start < n; start += maxBlock)
    {
        const int len = juce::jmin (maxBlock, n - start);
        float* chans[2] = { buffer.getWritePointer (0, start), numCh > 1 ? buffer.getWritePointer (1, start) : nullptr };
        processChunk (chans, numCh, len);
    }

    publishMeters();
}

void OpenMasterProcessor::processChunk (float* const* ch, int numCh, int n)
{
    // ---- input analysis
    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f;
        for (int c = 0; c < numCh; ++c)
        {
            const float x = ch[c][i];
            m += x;
            energy += (double) x * x;
            blockInPeak[c] = juce::jmax (blockInPeak[c], std::abs (x));
        }
        monoScratch[(size_t) i] = m / (float) numCh;
    }
    chunkLoudness = gainToDb ((float) std::sqrt (energy / (double) juce::jmax (1, n * numCh)));
    analyserIn.push (monoScratch.data(), n);
    inMeter.process (ch, numCh, n);

    const bool learning = learnRunning.load();
    if (learning)
    {
        learnAcc->windowIn.process (ch, numCh, n);
        learnAcc->songIn.process (ch, numCh, n);
    }

    // ---- input gain and macros
    for (int i = 0; i < n; ++i)
    {
        const float g = inGainSm.getNextValue();
        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }

    processTilt (ch, numCh, n); // first-order and cheap; always running avoids clicks when Tone leaves 0
    punch.process (ch, numCh, n, cur.punch); // always runs: keeps latency constant

    // ---- module chain
    const Order ord = order.load();
    for (int pos = 0; pos < NumModules; ++pos)
    {
        switch (orderAt (ord, pos))
        {
            case ModGate:   if (cur.gtOn) processGate (ch, numCh, n); break;
            case ModEQ:     if (cur.eqOn) processEq (ch, numCh, n); break;
            case ModComp:   if (cur.compOn) processComp (ch, numCh, n); break;
            case ModMulti:  if (cur.mbOn) processMultiband (ch, numCh, n); break;
            case ModSat:    processSaturation (ch, numCh, n); break; // always runs: keeps latency constant
            case ModReverb: if (cur.rvOn) reverb.process (ch, numCh, n, cur.rvMix); break;
            case ModStereo: if (numCh == 2 && (cur.stOn || std::abs (cur.widthMacro) > 0.005f)) processStereo (ch, numCh, n); break;
            case ModClip:   processClipper (ch, numCh, n); break;    // always runs: keeps latency constant
            case ModLimit:  limiter.process (ch, numCh, n, cur.limOn, dbToGain (cur.limGain)); break;
            default: break;
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const float g = outGainSm.getNextValue();
        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }

    // ---- measurement of what will actually be exported (before Level Match)
    outMeter.process (ch, numCh, n);
    truePeak.process (ch, numCh, n);
    if (learning)
        learnAcc->windowOut.process (ch, numCh, n);

    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f;
        for (int c = 0; c < numCh; ++c)
        {
            m += ch[c][i];
            blockOutPeak[c] = juce::jmax (blockOutPeak[c], std::abs (ch[c][i]));
        }
        monoScratch[(size_t) i] = m / (float) numCh;
    }
    analyserOut.push (monoScratch.data(), n);

    if (numCh == 2)
    {
        double ll = 0, rr = 0, lr = 0, mm = 0, ss = 0;
        for (int i = 0; i < n; ++i)
        {
            const double l = ch[0][i], r = ch[1][i];
            ll += l * l; rr += r * r; lr += l * r;
            const double m = 0.5 * (l + r), s = 0.5 * (l - r);
            mm += m * m; ss += s * s;
        }
        sumMM += mm;
        sumSS += ss;
        const double decay = std::exp (-(double) n / (0.3 * sr));
        liveLL = liveLL * decay + ll;
        liveRR = liveRR * decay + rr;
        liveLR = liveLR * decay + lr;
    }

    // ---- Learn bookkeeping
    if (learning)
    {
        auto& a = *learnAcc;
        if (chunkLoudness > -60.0f)
        {
            a.samples += n;
            // gain reduction is only judged on the louder parts of the song
            const float songLevel = a.songIn.integrated;
            if (songLevel < -99.0f || inMeter.momentary > songLevel - 6.0f)
            {
                if (cur.compOn) { a.compSum += compGrBlock; ++a.compCount; }
                if (cur.mbOn)
                {
                    for (int b = 0; b < 3; ++b)
                        a.mbSum[b] += mbGrBlock[b];
                    ++a.mbCount;
                }
            }
        }
        if (a.samples >= a.windowLength)
            finishLearnWindow();
    }

    // ---- Level Match: monitor the processed signal at the loudness of the input
    float targetDb = 0.0f;
    if (cur.lvlMatch)
    {
        targetDb = levelMatchDb;
        if (inMeter.shortTerm > -60.0f && outMeter.shortTerm > -60.0f)
            targetDb = juce::jlimit (-24.0f, 12.0f, inMeter.shortTerm - outMeter.shortTerm);
    }
    const float coef = 1.0f - (float) std::exp (-(double) n / (0.4 * sr));
    const float newDb = levelMatchDb + (targetDb - levelMatchDb) * coef;
    if (std::abs (newDb) > 1.0e-4f || std::abs (levelMatchDb) > 1.0e-4f)
    {
        const float g0 = dbToGain (levelMatchDb), g1 = dbToGain (newDb);
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
                ch[c][i] *= g0 + (g1 - g0) * ((float) i / (float) n);
    }
    levelMatchDb = newDb;
}

//==============================================================================
void OpenMasterProcessor::processTilt (float* const* ch, int numCh, int n)
{
    for (int c = 0; c < numCh; ++c)
        for (int i = 0; i < n; ++i)
            ch[c][i] = tiltHigh[(size_t) c].process (tiltLow[(size_t) c].process (ch[c][i]));
}

void OpenMasterProcessor::processGate (float* const* ch, int numCh, int n)
{
    float minDb = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        float level = 0.0f;
        for (int c = 0; c < numCh; ++c)
            level = juce::jmax (level, std::abs (ch[c][i]));
        const float g = gate.process (level);
        minDb = juce::jmin (minDb, gate.getReductionDb());
        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }
    gateGrBlock = juce::jmin (gateGrBlock, minDb);
}

void OpenMasterProcessor::processEq (float* const* ch, int numCh, int n)
{
    for (int c = 0; c < numCh; ++c)
    {
        auto& lc = eqLowCut[(size_t) c];
        auto& ls = eqLow[(size_t) c];
        auto& pk = eqMid[(size_t) c];
        auto& hs = eqHigh[(size_t) c];
        float* d = ch[c];
        for (int i = 0; i < n; ++i)
        {
            float x = d[i];
            if (cur.lowCutActive)
                x = lc.processSample (x);
            x = ls.processSample (x);
            x = pk.processSample (x);
            d[i] = hs.processSample (x);
        }
    }
}

void OpenMasterProcessor::processComp (float* const* ch, int numCh, int n)
{
    double grSum = 0.0;
    for (int i = 0; i < n; ++i)
    {
        // stereo-linked RMS of the high-passed side-chain
        float sq = 0.0f;
        for (int c = 0; c < numCh; ++c)
        {
            const float s = compScFilter[(size_t) c].processSample (ch[c][i]);
            sq += s * s;
        }
        const float level = compDetector.process (sq / (float) numCh) * 1.41421356f; // RMS of a sine reads as its peak

        const float gr = comp.process (level, cur.compThresh, cur.compRatio);
        grSum += gr;
        const float g = dbToGain (gr + cur.compMakeup);
        for (int c = 0; c < numCh; ++c)
        {
            const float x = ch[c][i];
            ch[c][i] = x + cur.compMix * (x * g - x);
        }
    }
    compGrBlock = (float) (grSum / (double) n);
}

void OpenMasterProcessor::processMultiband (float* const* ch, int numCh, int n)
{
    double grSum[3] {};
    for (int i = 0; i < n; ++i)
    {
        float bands[3][2] {};
        for (int c = 0; c < numCh; ++c)
        {
            float low = 0, rest = 0, mid = 0, high = 0;
            mbSplitLow.processSample (c, ch[c][i], low, rest);
            mbSplitHigh.processSample (c, rest, mid, high);
            bands[0][c] = mbAllpass.processSample (c, low);
            bands[1][c] = mid;
            bands[2][c] = high;
        }

        float gains[3];
        for (int b = 0; b < 3; ++b)
        {
            float sq = 0.0f;
            for (int c = 0; c < numCh; ++c)
                sq += bands[b][c] * bands[b][c];
            const float level = mbDetector[(size_t) b].process (sq / (float) numCh) * 1.41421356f;
            const float gr = mbComp[(size_t) b].process (level, cur.mbThr[b], cur.mbRatio);
            grSum[b] += gr;
            gains[b] = dbToGain (gr);
        }

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = bands[0][c] * gains[0] + bands[1][c] * gains[1] + bands[2][c] * gains[2];
    }
    for (int b = 0; b < 3; ++b)
        mbGrBlock[b] = (float) (grSum[b] / (double) n);
}

void OpenMasterProcessor::processSaturation (float* const* ch, int numCh, int n)
{
    if (cur.satOn)
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
                ch[c][i] = satPre[(size_t) c].processSample (ch[c][i]);

    juce::dsp::AudioBlock<float> block (ch, (size_t) numCh, (size_t) n);
    auto up = satOs->processSamplesUp (block);

    if (cur.satOn)
    {
        // Unity gain for small signals: quiet material passes clean, louder parts are rounded off.
        const float g = dbToGain (cur.satDrive);
        const float bias = cur.satWarmth * 0.3f;
        const float tb = std::tanh (bias);
        const float norm = 1.0f / (g * (1.0f - tb * tb));
        const float mix = cur.satMix;

        // First-order antiderivative anti-aliasing (ADAA) on top of 4x oversampling:
        // y = (F(u1) - F(u0)) / (u1 - u0), F = log cosh, which suppresses the folded
        // harmonics a plain tanh would create. The dry path takes the matching half-sample average.
        auto logCosh = [] (double u) { const double a = std::abs (u); return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994530942; };

        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            float* d = up.getChannelPointer (c);
            double x0 = satPrevIn[c];
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                const double x1 = d[i];
                const double u0 = g * x0 + bias, u1 = g * x1 + bias;
                const double du = u1 - u0;
                const double t = std::abs (du) > 1.0e-5 ? (logCosh (u1) - logCosh (u0)) / du
                                                        : std::tanh (0.5 * (u0 + u1));
                const float wet = (float) ((t - tb) * norm);
                const float dry = (float) (0.5 * (x0 + x1));
                d[i] = dry + mix * (wet - dry);
                x0 = x1;
            }
            satPrevIn[c] = x0;
        }
    }
    else
        for (size_t c = 0; c < up.getNumChannels(); ++c)
            satPrevIn[c] = up.getSample ((int) c, (int) up.getNumSamples() - 1);

    satOs->processSamplesDown (block);

    if (cur.satOn)
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
            {
                float y = satPost[(size_t) c].processSample (ch[c][i]);
                if (cur.satWarmth > 0.0f)
                    y = satDc[(size_t) c].process (y);
                ch[c][i] = y;
            }
}

void OpenMasterProcessor::processStereo (float* const* ch, int, int n)
{
    const bool bassMono = cur.stOn && cur.bassMono > 20.5f;
    for (int i = 0; i < n; ++i)
    {
        const float w = widthSm.getNextValue();
        const float l = ch[0][i], r = ch[1][i];
        const float m = 0.5f * (l + r);
        float s = 0.5f * (l - r) * w;
        if (bassMono)
            s = sideHighpass.processSample (0, s);
        ch[0][i] = m + s;
        ch[1][i] = m - s;
    }
}

void OpenMasterProcessor::processClipper (float* const* ch, int numCh, int n)
{
    juce::dsp::AudioBlock<float> block (ch, (size_t) numCh, (size_t) n);
    auto up = clipOs->processSamplesUp (block);

    if (cur.clipOn)
    {
        const float drive = dbToGain (cur.clipDrive);
        const float ceiling = dbToGain (cur.clipCeiling);
        const float knee = 0.75f * ceiling;
        const float range = ceiling - knee;

        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            float* d = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
            {
                const float x = d[i] * drive;
                const float a = std::abs (x);
                d[i] = a <= knee ? x : std::copysign (knee + range * std::tanh ((a - knee) / range), x);
            }
        }
    }

    clipOs->processSamplesDown (block);
}

//==============================================================================
void OpenMasterProcessor::resetStatsNow()
{
    outMeter.reset();
    truePeak.reset();
    sumMM = sumSS = 0.0;
}

void OpenMasterProcessor::requestStatsReset()
{
    meters.integrated = -100.0f;
    meters.truePeak = -100.0f;
    meters.plr = 0.0f;
    meters.lra = 0.0f;
    meters.width = 0.0f;
    resetRequested = true;
}

void OpenMasterProcessor::publishMeters()
{
    meters.momentary = outMeter.momentary;
    meters.shortTerm = outMeter.shortTerm;
    meters.integrated = outMeter.integrated;
    meters.lra = outMeter.loudnessRange;
    meters.inShortTerm = inMeter.shortTerm;

    const float tp = gainToDb (truePeak.maxPeak);
    meters.truePeak = tp;
    meters.plr = outMeter.integrated > -99.0f ? tp - outMeter.integrated : 0.0f;

    meters.width = sumMM > 1.0e-9 ? (float) (100.0 * std::sqrt (sumSS / sumMM)) : 0.0f;
    const double denom = std::sqrt (liveLL * liveRR);
    meters.correlation = denom > 1.0e-12 ? (float) (liveLR / denom) : 1.0f;

    meters.inPeakL = gainToDb (blockInPeak[0]);
    meters.inPeakR = gainToDb (blockInPeak[1]);
    meters.outPeakL = gainToDb (blockOutPeak[0]);
    meters.outPeakR = gainToDb (blockOutPeak[1]);

    meters.limiterGr = gainToDb (limiter.getAndResetMinGain());
    meters.compGr = cur.compOn ? compGrBlock : 0.0f;
    meters.gateGr = cur.gtOn ? gateGrBlock : 0.0f;
    for (int b = 0; b < 3; ++b)
        meters.mbGr[(size_t) b] = cur.mbOn ? mbGrBlock[b] : 0.0f;
    meters.levelMatchDb = levelMatchDb;
}

//==============================================================================
// Learn
void OpenMasterProcessor::startLearn()
{
    learnIteration = 0;
    learnIdleTicks = 0;
    learnSlope = 1.0f;
    learnProgress = 0.0f;
    learnState = LearnState::listening;
    learnMessage = "Listening... play the loudest part of the song.";
    learnWindowReady = false;
    learnResetRequested = true;
    startTimerHz (10);
}

void OpenMasterProcessor::cancelLearn()
{
    learnRunning = false;
    stopTimer();
    learnState = LearnState::idle;
    learnProgress = 0.0f;
    learnMessage = "Learn cancelled.";
}

void OpenMasterProcessor::finishLearnWindow()
{
    auto& a = *learnAcc;
    learnResult.windowIn = a.windowIn.integrated;
    learnResult.windowOut = a.windowOut.integrated;
    learnResult.songIn = a.songIn.integrated;
    learnResult.compGr = a.compCount > 0 ? (float) (a.compSum / a.compCount) : 0.0f;
    for (int b = 0; b < 3; ++b)
        learnResult.mbGr[(size_t) b] = a.mbCount > 0 ? (float) (a.mbSum[b] / a.mbCount) : 0.0f;

    a.windowIn.reset();
    a.windowOut.reset();
    a.samples = 0;
    a.compSum = 0.0;
    a.compCount = a.mbCount = 0;
    for (auto& m : a.mbSum) m = 0.0;

    learnRunning = false;            // paused until the message thread has applied the result
    learnWindowReady = true;
}

void OpenMasterProcessor::timerCallback()
{
    learnTick();
}

void OpenMasterProcessor::learnTick()
{
    if (learnState != LearnState::listening)
    {
        stopTimer();
        return;
    }

    if (! learnWindowReady.exchange (false))
    {
        if (++learnIdleTicks > 50)
            learnMessage = "Waiting for audio... start playback in your DAW.";
        return;
    }

    learnIdleTicks = 0;
    applyLearnWindow();
}

void OpenMasterProcessor::applyLearnWindow()
{
    const float target = raw.tgtLufs->load();
    const float songIn = learnResult.songIn.load();
    const float winIn = learnResult.windowIn.load();
    const float winOut = learnResult.windowOut.load();

    const auto& list = presets();
    const bool hasPreset = juce::isPositiveAndBelow (currentPreset, (int) list.size());
    const float compTarget = hasPreset ? list[(size_t) currentPreset].compGr : 1.5f;
    const float mbTarget = hasPreset ? list[(size_t) currentPreset].mbGr : 1.0f;

    if (songIn < -60.0f || winIn < -60.0f || winOut < -90.0f)
    {
        learnRunning = true;
        learnMessage = "Signal too quiet - play a louder section.";
        return;
    }

    // 1. Gate threshold just above the noise floor (first window only)
    if (learnIteration == 0 && raw.gtOn->load() >= 0.5f)
        setParameterValue ("gtThresh", juce::jlimit (-80.0f, -20.0f, songIn - 28.0f));

    float worstGrError = 0.0f;

    // 2. Compressor threshold for the preset's gain-reduction goal
    if (raw.compOn->load() >= 0.5f && compTarget > 0.0f)
    {
        const float measured = -learnResult.compGr.load();
        const float error = compTarget - measured;
        worstGrError = juce::jmax (worstGrError, std::abs (error));
        setParameterValue ("compThresh", juce::jlimit (-40.0f, 0.0f, raw.compThresh->load() - 0.8f * error));
    }

    // 3. Multiband thresholds
    if (raw.mbOn->load() >= 0.5f && mbTarget > 0.0f)
    {
        const char* ids[] = { "mbThrLow", "mbThrMid", "mbThrHigh" };
        for (int b = 0; b < 3; ++b)
        {
            const float measured = -learnResult.mbGr[(size_t) b].load();
            const float error = mbTarget - measured;
            worstGrError = juce::jmax (worstGrError, std::abs (error));
            setParameterValue (ids[b], juce::jlimit (-40.0f, 0.0f, getParameterValue (ids[b]) - 0.8f * error));
        }
    }

    // 4. Loudness: drive the limiter (or trim the output) so the whole song lands on the target
    const float needed = target - songIn;
    const float current = winOut - winIn;
    const float error = needed - current;
    const float gainNow = raw.limGain->load() + juce::jmin (0.0f, raw.outGain->load());

    // Limiting is non-linear (+1 dB drive gives less than +1 LU), so estimate the slope
    // from the previous pass (secant method) and step by error / slope.
    if (learnIteration > 0 && std::abs (gainNow - learnPrevGain) > 0.2f)
        learnSlope = juce::jlimit (0.25f, 1.0f, (current - learnPrevTransfer) / (gainNow - learnPrevGain));
    learnPrevGain = gainNow;
    learnPrevTransfer = current;
    const float total = gainNow + juce::jlimit (-12.0f, 12.0f, 0.9f * error / learnSlope);

    if (total >= 0.0f)
    {
        setParameterValue ("limOn", 1.0f);
        setParameterValue ("limGain", juce::jmin (18.0f, total));
        setParameterValue ("outGain", 0.0f);
    }
    else
    {
        setParameterValue ("limGain", 0.0f);
        setParameterValue ("outGain", juce::jmax (-24.0f, total));
    }

    ++learnIteration;
    learnProgress = juce::jmin (1.0f, (float) learnIteration / (float) learnMaxIterations);

    const bool atLimit = total >= 18.0f;
    const bool converged = std::abs (error) < 0.3f && worstGrError < 0.4f;
    if ((learnIteration >= 3 && (converged || (atLimit && learnIteration >= 4))) || learnIteration >= learnMaxIterations)
    {
        learnState = LearnState::done;
        learnProgress = 1.0f;
        if (atLimit)
            learnMessage = "Done, but the limiter is at its 18 dB limit (about "
                         + juce::String (songIn + current, 1) + " LUFS). Lower the target or use the Clipper.";
        else
            learnMessage = juce::String ("Done: tuned for ") + juce::String (target, 1) + " LUFS. Fine-tune by ear.";
        stopTimer();
        requestStatsReset();
        return;
    }

    learnMessage = "Listening... pass " + juce::String (learnIteration + 1) + " of up to " + juce::String (learnMaxIterations);
    learnRunning = true;
}

//==============================================================================
void OpenMasterProcessor::setOrder (Order packed)
{
    if (isValidOrder (packed))
        order.store (packed);
}

void OpenMasterProcessor::moveModule (int module, int delta)
{
    const Order ord = order.load();
    const int pos = positionOf (ord, module);
    if (pos < 0)
        return;
    moveModuleTo (module, pos + delta);
}

void OpenMasterProcessor::moveModuleTo (int module, int position)
{
    if (! juce::isPositiveAndBelow (position, (int) NumModules))
        return;
    order.store (om::moveTo (order.load(), module, position));
}

juce::ValueTree OpenMasterProcessor::captureChain()
{
    juce::ValueTree chain ("OpenMasterChain");
    chain.setProperty ("version", 2, nullptr);
    chain.setProperty ("order", juce::String ((juce::int64) order.load()), nullptr);
    chain.setProperty ("preset", currentPreset, nullptr);
    chain.appendChild (apvts.copyState(), nullptr);
    return chain;
}

void OpenMasterProcessor::applyChain (const juce::ValueTree& chain)
{
    if (! chain.hasType ("OpenMasterChain"))
        return;

    const auto params = chain.getChildWithName (apvts.state.getType());
    if (params.isValid())
        apvts.replaceState (params.createCopy());

    if ((int) chain.getProperty ("version", 1) >= 2)
        setOrder ((Order) chain.getProperty ("order").toString().getLargeIntValue());
    else
        setOrder (defaultOrder());

    currentPreset = chain.getProperty ("preset", -1);
}

void OpenMasterProcessor::applyPreset (int index)
{
    const auto& list = presets();
    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return;

    if (learnState == LearnState::listening)
        cancelLearn();

    // Reset every parameter except the input trim and the Level Match switch.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (rp->getParameterID() != "inGain" && rp->getParameterID() != "lvlMatch")
            {
                rp->beginChangeGesture();
                rp->setValueNotifyingHost (rp->getDefaultValue());
                rp->endChangeGesture();
            }

    const auto& preset = list[(size_t) index];
    for (const auto& [id, value] : preset.values)
        setParameterValue (id, value);

    setParameterValue ("tgtLufs", preset.targetLufs);
    setParameterValue ("limCeiling", preset.ceiling);

    order.store (preset.order.empty() ? defaultOrder() : packOrder (preset.order));
    currentPreset = index;
    learnState = LearnState::idle;
    learnMessage = "Press Learn and play the loudest part of the song.";
    requestStatsReset();
}

void OpenMasterProcessor::applyDeliveryTarget (int index)
{
    const auto& list = deliveryTargets();
    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return;
    setParameterValue ("tgtLufs", list[(size_t) index].lufs);
    setParameterValue ("limCeiling", list[(size_t) index].ceiling);
}

//==============================================================================
bool OpenMasterProcessor::isSlotUsed (int slot) const
{
    const juce::ScopedLock sl (slotLock);
    return juce::isPositiveAndBelow (slot, numSlots) && (slot == activeSlot || slots[(size_t) slot].isValid());
}

void OpenMasterProcessor::switchToSlot (int slot)
{
    if (! juce::isPositiveAndBelow (slot, numSlots) || slot == activeSlot)
        return;

    if (learnState == LearnState::listening)
        cancelLearn();

    {
        const juce::ScopedLock sl (slotLock);
        slots[(size_t) activeSlot] = captureChain();

        // An empty slot starts as a copy of the current chain, so you can branch and compare.
        if (slots[(size_t) slot].isValid())
            applyChain (slots[(size_t) slot]);

        slots[(size_t) slot] = captureChain();
        activeSlot = slot;
    }

    slotStats[(size_t) slot] = {};
    requestStatsReset();
}

void OpenMasterProcessor::clearSlot (int slot)
{
    if (! juce::isPositiveAndBelow (slot, numSlots) || slot == activeSlot)
        return;

    const juce::ScopedLock sl (slotLock);
    slots[(size_t) slot] = {};
    slotStats[(size_t) slot] = {};
}

//==============================================================================
void OpenMasterProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree root ("OpenMasterState");
    root.setProperty ("version", 2, nullptr);
    root.setProperty ("order", juce::String ((juce::int64) order.load()), nullptr);
    root.setProperty ("preset", currentPreset, nullptr);
    root.appendChild (apvts.copyState(), nullptr);

    juce::ValueTree slotTree ("Slots");
    {
        const juce::ScopedLock sl (slotLock);
        root.setProperty ("activeSlot", activeSlot, nullptr);
        for (int i = 0; i < numSlots; ++i)
        {
            juce::ValueTree s ("Slot");
            s.setProperty ("index", i, nullptr);
            if (i != activeSlot && slots[(size_t) i].isValid())
                s.appendChild (slots[(size_t) i].createCopy(), nullptr);
            slotTree.appendChild (s, nullptr);
        }
    }
    root.appendChild (slotTree, nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, destData);
}

void OpenMasterProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr)
        return;

    const auto root = juce::ValueTree::fromXml (*xml);
    if (! root.hasType ("OpenMasterState"))
        return;

    const auto params = root.getChildWithName (apvts.state.getType());
    if (params.isValid())
        apvts.replaceState (params.createCopy());

    if ((int) root.getProperty ("version", 1) >= 2)
        setOrder ((Order) root.getProperty ("order").toString().getLargeIntValue());
    else
        setOrder (defaultOrder());

    currentPreset = root.getProperty ("preset", -1);

    {
        const juce::ScopedLock sl (slotLock);
        for (auto& s : slots)
            s = {};

        const auto slotTree = root.getChildWithName ("Slots");
        for (const auto& s : slotTree)
        {
            const int idx = s.getProperty ("index", -1);
            if (juce::isPositiveAndBelow (idx, numSlots) && s.getNumChildren() > 0)
                slots[(size_t) idx] = s.getChild (0).createCopy();
        }

        activeSlot = juce::jlimit (0, numSlots - 1, (int) root.getProperty ("activeSlot", 0));
        slots[(size_t) activeSlot] = captureChain();
    }

    for (auto& st : slotStats)
        st = {};
    requestStatsReset();
}

//==============================================================================
juce::AudioProcessorEditor* OpenMasterProcessor::createEditor()
{
    return new OpenMasterEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new OpenMasterProcessor();
}
