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

    for (auto* filters : { &compScFilter, &satPre, &satPost })
        for (auto& f : *filters)
            f.coefficients = unityCoefficients();

    slots[0] = captureChain();
    addListener (&gestures);
    restartHistory();
    learnMessage = "Press Learn and play the loudest part of the song.";
}

OpenMasterProcessor::~OpenMasterProcessor()
{
    stopTimer();
    referenceAbort = true;
    loader.removeAllJobs (true, 10000);
    removeListener (&gestures);
}

//==============================================================================
// Reference track: read, measured and resampled on a background thread
void OpenMasterProcessor::queueReference (const juce::String& path)
{
    {
        const juce::ScopedLock sl (referenceLock);
        referencePath = path;
        referenceError = {};
    }
    ++referenceJobs;
    loader.addJob ([this, path]
    {
        auto isCurrent = [&] { const juce::ScopedLock sl (referenceLock); return path == referencePath; };
        if (isCurrent() && ! referenceAbort.load())
        {
            juce::String error;
            auto track = om::ReferenceTrack::load (juce::File (path), sessionRate.load(), referenceAbort, error);
            const juce::ScopedLock sl (referenceLock);
            if (path == referencePath)
            {
                referenceError = error;
                reference = track;
                auto play = track;
                {
                    const juce::SpinLock::ScopedLockType spin (referencePlayLock);
                    std::swap (referencePlay, play);
                }
                // the previous track is released here, never on the audio thread
            }
        }
        --referenceJobs;
    });
}

void OpenMasterProcessor::loadReference (const juce::File& file) { queueReference (file.getFullPathName()); }

void OpenMasterProcessor::clearReference()
{
    monitorReference = false;
    const juce::ScopedLock sl (referenceLock);
    referencePath = referenceError = {};
    reference = nullptr;
    std::shared_ptr<const om::ReferenceTrack> old;
    const juce::SpinLock::ScopedLockType spin (referencePlayLock);
    std::swap (referencePlay, old);
}

std::shared_ptr<const om::ReferenceTrack> OpenMasterProcessor::getReference() const
{
    const juce::ScopedLock sl (referenceLock);
    return reference;
}

juce::String OpenMasterProcessor::getReferenceError() const
{
    const juce::ScopedLock sl (referenceLock);
    return referenceError;
}

//==============================================================================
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

    for (auto& s : smooth)
        s.reset (sr, 0.03);
    for (auto& f : fades)
        f.prepare (sr);
    for (auto* f : { &lowCutFade, &bassMonoFade, &bypassFade, &deltaFade, &monoFade, &sideFade, &soloFade, &referenceFade })
        f->prepare (sr);
    for (auto* set : { &scratch, &dryOut, &control })
        for (auto& v : *set)
            v.assign ((size_t) maxBlock, 0.0f);
    warmUp.fill (0);
    activeOrder = order.load();
    orderGain = 1.0f;

    for (auto& b : soloBand)
        b.prepare (sr, EqBand::Shape::bandPass);
    widenLow = 0.0f;
    widenCoef = 1.0f - (float) std::exp (-juce::MathConstants<double>::twoPi * 200.0 / sr);

    eqLowCut.prepare (sr, EqBand::Shape::highPass);
    eqLow.prepare (sr, EqBand::Shape::lowShelf);
    eqMid.prepare (sr, EqBand::Shape::bell);
    eqHigh.prepare (sr, EqBand::Shape::highShelf);
    eqAir.prepare (sr, EqBand::Shape::air);

    for (auto* filters : { &compScFilter, &satPre, &satPost })
        for (auto& f : *filters)
            f.reset();
    for (auto* shelves : { &tiltLow, &tiltHigh })
        for (auto& f : *shelves)
            f.reset();
    tiltCache = -1000.0f;
    compScCache = -1.0f;
    satPrevIn.fill (0.0);
    clipPrevIn.fill (0.0);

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

    // Linear-phase oversampling for the non-linear stages (4x saturation, 8x clipper)
    using Os = juce::dsp::Oversampling<float>;
    satOs  = std::make_unique<Os> (2, 2, Os::filterHalfBandFIREquiripple, true, true);
    clipOs = std::make_unique<Os> (2, 3, Os::filterHalfBandFIREquiripple, true, true);
    satOs->initProcessing ((size_t) maxBlock);
    clipOs->initProcessing ((size_t) maxBlock);
    const int satLatency = juce::roundToInt (satOs->getLatencyInSamples()), clipLatency = juce::roundToInt (clipOs->getLatencyInSamples());
    satAlign.prepare (2, satLatency);
    clipAlign.prepare (2, clipLatency);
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
    monoLoss.prepare (sr);
    clipDetector.reset();

    // the reference has to run at the session's sample rate
    if (! juce::exactlyEqual (sessionRate.exchange (sr), sr))
    {
        juce::String path;
        { const juce::ScopedLock sl (referenceLock); path = referencePath; }
        if (path.isNotEmpty())
            queueReference (path);
    }
    dynamicsHistory.prepare (sr);
    learnAcc->windowIn.prepare (sr);
    learnAcc->windowOut.prepare (sr);
    learnAcc->songIn.prepare (sr);
    sumMM = sumSS = liveLL = liveRR = liveLR = 0.0;
    levelMatchDb = loudnessOffsetDb = 0.0f;
    limiterGrHold = 0.0f;
    monoScratch.assign ((size_t) maxBlock, 0.0f);

    const int latency = satLatency + clipLatency + limiter.getLatency() + punch.getLatency();
    dryDelay.prepare (2, latency);
    setLatencySamples (latency);

    updateParameters();

    snapParameters = true; // the first block starts on the current settings
}

void OpenMasterProcessor::reset()
{
    // Called by hosts when playback restarts, possibly on the audio thread: clears delays and
    // tails without allocating anything.
    if (satOs == nullptr)
        return;
    satOs->reset();
    clipOs->reset();
    satAlign.reset();
    clipAlign.reset();
    dryDelay.reset();
    punch.reset();
    limiter.reset();
    reverb.reset();
    satPrevIn.fill (0.0);
    clipPrevIn.fill (0.0);
}

/** Jumps to the current settings instead of gliding or fading in from older ones. */
void OpenMasterProcessor::snapToParameters()
{
    for (auto& s : smooth)
        s.setCurrentAndTargetValue (s.getTargetValue());
    const bool on[] = { cur.gtOn, cur.eqOn, cur.compOn, cur.mbOn, cur.satOn, cur.rvOn, cur.stOn || std::abs (cur.widthMacro) > 0.005f, cur.clipOn, cur.limOn };
    for (int m = 0; m < NumModules; ++m)
        fades[(size_t) m].snap (on[m]);
    lowCutFade.snap (cur.lowCutActive);
    bassMonoFade.snap (cur.bassMonoActive);
    bypassFade.snap (raw.bypass->load() >= 0.5f);
    deltaFade.snap (false);
    monoFade.snap (false);
    sideFade.snap (false);
    soloFade.snap (false);
    referenceFade.snap (false);
}

//==============================================================================
void OpenMasterProcessor::updateParameters()
{
    auto on = [] (std::atomic<float>* p) { return p->load() >= 0.5f; };
    auto glide = [this] (Smoothed id, float value) { smooth[(size_t) id].setTargetValue (value); };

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

    cur.punch = raw.mPunch->load() * 0.01f;
    cur.widthMacro = raw.mWidth->load() * 0.01f;
    const float glue = raw.mGlue->load() * 0.01f;

    glide (SmIn, dbToGain (raw.inGain->load()));
    glide (SmOut, dbToGain (raw.outGain->load()));
    glide (SmTone, raw.mTone->load() * 0.01f);
    const float baseWidth = cur.stOn ? raw.stWidth->load() * 0.01f : 1.0f;
    glide (SmWidth, baseWidth * (1.0f + 0.5f * cur.widthMacro));

    const float nyq = (float) sr * 0.45f;

    gate.setParameters (raw.gtThresh->load(), raw.gtRange->load(), raw.gtRatio->load(),
                        raw.gtAttack->load(), raw.gtHold->load(), raw.gtRelease->load());

    // Equaliser (the bands glide to these targets)
    cur.lowCutActive = raw.eqLowCut->load() > 10.5f;
    eqLowCut.setTarget (raw.eqLowCut->load(), 0.0, 1.0);
    eqLow.setTarget (raw.eqLowFreq->load(), raw.eqLowGain->load(), 1.0);
    eqMid.setTarget (raw.eqMidFreq->load(), raw.eqMidGain->load(), raw.eqMidQ->load());
    // two filters whose gains glide, so switching between Shelf and Air does not click
    const bool airBand = raw.eqHighType->load() >= 0.5f;
    eqHigh.setTarget (raw.eqHighFreq->load(), airBand ? 0.0 : raw.eqHighGain->load(), 1.0);
    eqAir.setTarget (raw.eqHighFreq->load(), airBand ? raw.eqHighGain->load() : 0.0, 1.0);

    // Compressor (Glue macro lowers the threshold and raises the ratio)
    glide (SmCompThr, raw.compThresh->load() - 10.0f * glue);
    glide (SmCompRatio, raw.compRatio->load() + 1.0f * glue);
    glide (SmCompMakeup, raw.compMakeup->load());
    glide (SmCompMix, raw.compMix->load() * 0.01f);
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
    glide (SmMbLow, raw.mbThrLow->load());
    glide (SmMbMid, raw.mbThrMid->load());
    glide (SmMbHigh, raw.mbThrHigh->load());
    glide (SmMbRatio, raw.mbRatio->load());
    // One low-frequency cycle lasts tens of milliseconds, a hi-hat hit only a few: the two controls
    // set the mid band, the low band reacts slower and the high band faster.
    constexpr float bandSpeed[] { 1.6f, 1.0f, 0.5f };
    for (size_t b = 0; b < 3; ++b)
        mbComp[b].setTimes (raw.mbAttack->load() * bandSpeed[b], raw.mbRelease->load() * (0.5f + 0.5f * bandSpeed[b]));

    // Saturation
    glide (SmSatDrive, raw.satDrive->load());
    glide (SmSatWarmth, raw.satWarmth->load() * 0.01f);
    glide (SmSatMix, raw.satMix->load() * 0.01f);

    // Reverb
    glide (SmRvMix, raw.rvMix->load() * 0.01f);
    reverb.setParameters (raw.rvSize->load() * 0.01f, raw.rvDecay->load(), raw.rvPreDelay->load(),
                          raw.rvLowCut->load(), raw.rvHighCut->load(), raw.rvWidth->load() * 0.01f);

    // Stereo
    const float bassMono = raw.stBassMono->load();
    cur.bassMonoActive = cur.stOn && bassMono > 20.5f;
    if (cur.bassMonoActive && ! juce::exactlyEqual (bassMono, sideHpCache))
    {
        sideHpCache = bassMono;
        sideHighpass.setCutoffFrequency (juce::jmin (bassMono, nyq));
    }

    // Clipper & limiter
    glide (SmClipDrive, raw.clipDrive->load());
    glide (SmClipCeil, raw.clipCeiling->load());
    glide (SmLimGain, raw.limGain->load());
    smooth[SmLimCeil].setCurrentAndTargetValue (raw.limCeiling->load()); // the limiter's own look-ahead does the smoothing
    limiter.setParameters (raw.limRelease->load(), raw.limLink->load() * 0.01f, juce::roundToInt (raw.limStyle->load()));
}

//==============================================================================
void OpenMasterProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Only reached if a host ignores the bypass parameter: keep the reported latency.
    juce::ScopedNoDenormals noDenormals;
    const int numCh = juce::jmin (2, buffer.getNumChannels());
    if (satOs == nullptr)
        return;
    for (int i = 0; i < buffer.getNumSamples(); ++i)
    {
        float frame[2] {};
        for (int c = 0; c < numCh; ++c) frame[c] = buffer.getSample (c, i);
        dryDelay.process (frame, numCh);
        for (int c = 0; c < numCh; ++c) buffer.setSample (c, i, frame[c]);
    }
}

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
        a.compSum = a.limSum = 0.0;
        a.compCount = a.mbCount = a.limCount = 0;
        a.inPeak = a.clipInPeak = 0.0f;
        for (auto& m : a.mbSum) m = 0.0;
        learnRunning = true;
    }

    updateParameters();
    if (std::exchange (snapParameters, false))
        snapToParameters();

    blockInPeak[0] = blockInPeak[1] = blockOutPeak[0] = blockOutPeak[1] = 0.0f;
    compGrBlock = gateGrBlock = limiterGrBlock = 0.0f;
    for (auto& g : mbGrBlock) g = 0.0f;

    const int n = buffer.getNumSamples();
    for (int start = 0; start < n; start += maxBlock)
    {
        const int len = juce::jmin (maxBlock, n - start);
        float* chans[2] = { buffer.getWritePointer (0, start), numCh > 1 ? buffer.getWritePointer (1, start) : nullptr };
        processChunk (chans, numCh, len);
    }

    // peak-hold with a 12 dB/s fall, so the display never misses a short reduction
    limiterGrHold = juce::jmin (limiterGrBlock, limiterGrHold + 12.0f * (float) (n / sr));
    publishMeters();
}

void OpenMasterProcessor::processChunk (float* const* ch, int numCh, int n)
{
    // ---- input analysis
    double energy = 0.0;
    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f, frame[2] {};
        for (int c = 0; c < numCh; ++c)
        {
            const float x = ch[c][i];
            frame[c] = x;
            m += x;
            energy += (double) x * x;
            blockInPeak[c] = juce::jmax (blockInPeak[c], std::abs (x));
        }
        monoScratch[(size_t) i] = m / (float) numCh;
        dryDelay.process (frame, numCh);
        for (int c = 0; c < numCh; ++c)
            dryOut[(size_t) c][(size_t) i] = frame[c];
    }
    chunkLoudness = gainToDb ((float) std::sqrt (energy / (double) juce::jmax (1, n * numCh)));
    analyserIn.push (monoScratch.data(), n);
    inMeter.process (ch, numCh, n);
    clipDetector.process (ch, numCh, n);

    const bool learning = learnRunning.load();
    if (learning)
    {
        learnAcc->windowIn.process (ch, numCh, n);
        learnAcc->songIn.process (ch, numCh, n);
        for (int c = 0; c < numCh; ++c)
            learnAcc->inPeak = juce::jmax (learnAcc->inPeak, juce::FloatVectorOperations::findMaximum (ch[c], n),
                                           -juce::FloatVectorOperations::findMinimum (ch[c], n));
    }

    // ---- input gain and macros
    for (int i = 0; i < n; ++i)
    {
        const float g = smooth[SmIn].getNextValue();
        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }

    processTilt (ch, numCh, n);              // unity at Tone 0
    punch.process (ch, numCh, n, cur.punch); // always runs: keeps latency constant

    // ---- module chain
    const Order wanted = order.load();
    if (wanted != activeOrder && orderGain <= 0.0f)
        activeOrder = wanted;                // re-ordered while silent (see below)

    for (int pos = 0; pos < NumModules; ++pos)
    {
        const int m = orderAt (activeOrder, pos);
        switch (m)
        {
            case ModGate:   faded (m, cur.gtOn, ch, numCh, n, [&] { processGate (ch, numCh, n); }); break;
            case ModEQ:     faded (m, cur.eqOn, ch, numCh, n, [&] { processEq (ch, numCh, n); }); break;
            case ModComp:   faded (m, cur.compOn, ch, numCh, n, [&] { processComp (ch, numCh, n); }); break;
            case ModMulti:  faded (m, cur.mbOn, ch, numCh, n, [&] { processMultiband (ch, numCh, n); }); break;
            case ModSat:    processSaturation (ch, numCh, n); break; // keeps its latency when off
            case ModReverb: faded (m, cur.rvOn, ch, numCh, n, [&]
                            {
                                for (int i = 0; i < n; ++i) control[0][(size_t) i] = smooth[SmRvMix].getNextValue();
                                reverb.process (ch, numCh, n, control[0].data());
                            }); break;
            case ModStereo: if (numCh == 2)
                                faded (m, cur.stOn || std::abs (cur.widthMacro) > 0.005f, ch, numCh, n, [&] { processStereo (ch, numCh, n); });
                            break;
            case ModClip:   processClipper (ch, numCh, n); break;    // keeps its latency when off
            case ModLimit:  processLimiter (ch, numCh, n); break;
            default: break;
        }
    }

    // A new module order is swapped in under a short dip (about 5 ms) instead of a click.
    const float orderStep = (float) (1.0 / (0.005 * sr));
    const bool swapping = wanted != activeOrder;
    for (int i = 0; i < n; ++i)
    {
        orderGain = juce::jlimit (0.0f, 1.0f, orderGain + (swapping ? -orderStep : orderStep));
        const float g = smooth[SmOut].getNextValue() * orderGain;
        for (int c = 0; c < numCh; ++c)
            ch[c][i] *= g;
    }

    // ---- measurement of what will actually be exported (before Level Match and monitoring)
    outMeter.process (ch, numCh, n);
    truePeak.process (ch, numCh, n);
    if (learning)
        learnAcc->windowOut.process (ch, numCh, n);

    float chunkPeak = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        float m = 0.0f;
        for (int c = 0; c < numCh; ++c)
        {
            m += ch[c][i];
            const float a = std::abs (ch[c][i]);
            chunkPeak = juce::jmax (chunkPeak, a);
            blockOutPeak[c] = juce::jmax (blockOutPeak[c], a);
        }
        monoScratch[(size_t) i] = m / (float) numCh;
    }
    analyserOut.push (monoScratch.data(), n);
    dynamicsHistory.push (n, chunkPeak, limiterGrChunk, cur.compOn ? compGrBlock : 0.0f, outMeter.shortTerm);

    if (numCh == 2)
    {
        monoLoss.process (ch[0], ch[1], n);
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
                a.limSum += limiterGrChunk;
                ++a.limCount;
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

    processOutputStage (ch, numCh, n);
}

/** Level Match, Bypass, Delta, Mono and dither: everything after the measurement point. */
void OpenMasterProcessor::processOutputStage (float* const* ch, int numCh, int n)
{
    float* const scratchPointers[2] { scratch[0].data(), scratch[1].data() };

    // An export must contain the master, whatever was left switched on for listening.
    const bool exporting = isNonRealtime();

    float offsetTarget = loudnessOffsetDb;
    if (inMeter.shortTerm > -60.0f && outMeter.shortTerm > -60.0f)
        offsetTarget = juce::jlimit (-24.0f, 12.0f, inMeter.shortTerm - outMeter.shortTerm);
    const float coef = 1.0f - (float) std::exp (-(double) n / (0.4 * sr));
    const float offset0 = dbToGain (loudnessOffsetDb);
    loudnessOffsetDb += (offsetTarget - loudnessOffsetDb) * coef;
    const float offset1 = dbToGain (loudnessOffsetDb);

    const float matchTarget = cur.lvlMatch && ! exporting ? loudnessOffsetDb : 0.0f;
    const float match0 = dbToGain (levelMatchDb);
    levelMatchDb = exporting ? 0.0f : levelMatchDb + (matchTarget - levelMatchDb) * coef;
    if (std::abs (levelMatchDb) < 1.0e-4f && ! cur.lvlMatch)
        levelMatchDb = 0.0f;
    const float match1 = dbToGain (levelMatchDb);

    const bool bypass = raw.bypass->load() >= 0.5f;
    const bool delta = monitorDelta.load() && ! exporting && ! bypass, mono = monitorMono.load() && ! exporting && numCh == 2;
    const bool sideOnly = monitorSide.load() && ! exporting && numCh == 2 && ! mono;

    // Reference track, at the loudness of whatever it is compared with
    const juce::SpinLock::ScopedTryLockType spin (referencePlayLock);
    const auto* track = spin.isLocked() ? referencePlay.get() : nullptr;
    if (track != nullptr && (! juce::exactlyEqual (track->sampleRate, sr) || track->audio.getNumSamples() == 0))
        track = nullptr;
    const bool listenReference = monitorReference.load() && track != nullptr && ! exporting;
    if (track != nullptr && ! referenceFade.isOff (listenReference))
    {
        const auto& compared = bypass ? inMeter : outMeter;
        const float level = compared.integrated > -60.0f ? compared.integrated : compared.shortTerm;
        const float shift = level > -60.0f ? level - track->lufs + (bypass ? 0.0f : levelMatchDb) : 0.0f;
        const float wanted = dbToGain (juce::jmin (shift, -track->truePeakDb)); // never louder than full scale
        if (referenceGain <= 0.0f)
            referenceGain = wanted;
        referenceGain += (wanted - referenceGain) * coef;
    }
    else
        referenceGain = 0.0f;
    if (track == nullptr)
        referenceFade.snap (false);

    for (int i = 0; i < n; ++i)
    {
        const float t = (float) (i + 1) / (float) n;
        const float match = match0 + (match1 - match0) * t, offset = offset0 + (offset1 - offset0) * t;
        const float b = bypassFade.next (bypass), d = deltaFade.next (delta), m = monoFade.next (mono);
        for (int c = 0; c < numCh; ++c)
        {
            const float wet = ch[c][i], dry = dryOut[(size_t) c][(size_t) i];
            float y = wet * match;
            if (d > 0.0f) y += d * ((wet * offset - dry) - y);
            if (b > 0.0f) y = b >= 1.0f ? dry : y + b * (dry - y);
            ch[c][i] = y;
        }
        if (track != nullptr)
            if (const float r = referenceFade.next (listenReference); r > 0.0f)
            {
                if (referencePos >= track->audio.getNumSamples())
                    referencePos = 0;
                for (int c = 0; c < numCh; ++c)
                {
                    const float x = numCh == 1 ? 0.5f * (track->audio.getSample (0, referencePos) + track->audio.getSample (1, referencePos))
                                               : track->audio.getSample (c, referencePos);
                    ch[c][i] += r * (x * referenceGain - ch[c][i]);
                }
                ++referencePos;
            }
        if (m > 0.0f)
        {
            const float mid = 0.5f * (ch[0][i] + ch[1][i]);
            ch[0][i] += m * (mid - ch[0][i]);
            ch[1][i] += m * (mid - ch[1][i]);
        }
        const float so = sideFade.next (sideOnly);
        if (so > 0.0f)
        {
            const float side = 0.5f * (ch[0][i] - ch[1][i]); // the same signal in both speakers
            ch[0][i] += so * (side - ch[0][i]);
            ch[1][i] += so * (side - ch[1][i]);
        }
    }

    // Frequency solo from the analyser (Alt + mouse)
    const float soloHz = exporting ? 0.0f : monitorSoloHz.load();
    if (! soloFade.isOff (soloHz > 0.0f))
    {
        for (int c = 0; c < numCh; ++c)
            std::copy_n (ch[c], n, scratch[(size_t) c].data());
        for (auto& b : soloBand)
        {
            if (soloHz > 0.0f)
                b.setTarget (soloHz, 0.0, 2.0);
            b.process (scratchPointers, numCh, n);
        }
        for (int i = 0; i < n; ++i)
        {
            const float a = soloFade.next (soloHz > 0.0f);
            for (int c = 0; c < numCh; ++c)
                ch[c][i] += a * (scratch[(size_t) c][(size_t) i] - ch[c][i]);
        }
    }

    // TPDF dither: two uniform values, +/-1 LSB triangular, then rounding to the target word length
    const int ditherMode = juce::roundToInt (raw.dither->load());
    if (ditherMode > 0 && ! bypass)
    {
        const float scale = ditherMode == 1 ? 32768.0f : 8388608.0f;
        const float top = (scale - 1.0f) / scale;
        for (int c = 0; c < numCh; ++c)
        {
            auto& rnd = ditherRandom[(size_t) c];
            for (int i = 0; i < n; ++i)
            {
                const double noise = (double) rnd.nextFloat() - (double) rnd.nextFloat();
                ch[c][i] = juce::jlimit (-1.0f, top, (float) (std::floor ((double) ch[c][i] * scale + noise + 0.5) / scale));
            }
        }
    }
}

//==============================================================================
/** Runs a module with a click-free switch: while it turns on or off, dry and wet are cross-faded. */
template <typename Fn>
void OpenMasterProcessor::faded (int module, bool on, float* const* ch, int numCh, int n, Fn&& process)
{
    auto& fade = fades[(size_t) module];
    if (fade.isOff (on))
    {
        warmUp[(size_t) module] = 0;
        return;
    }
    if (fade.isSteadyOn (on))
    {
        process();
        return;
    }

    if (module == ModReverb && warmUp[(size_t) module] == 0)
        reverb.reset(); // no tail from the last time it was used
    warmUp[(size_t) module] = 1;

    for (int c = 0; c < numCh; ++c)
        std::copy_n (ch[c], n, scratch[(size_t) c].data());
    process();
    for (int i = 0; i < n; ++i)
    {
        const float a = fade.next (on);
        for (int c = 0; c < numCh; ++c)
        {
            const float dry = scratch[(size_t) c][(size_t) i];
            ch[c][i] = dry + a * (ch[c][i] - dry);
        }
    }
}

/** Same for oversampled modules. Switched off, they are a pure delay: bit-transparent, same latency. */
template <typename Fn>
void OpenMasterProcessor::oversampled (int module, bool on, juce::dsp::Oversampling<float>& os, om::DelayLine& align,
                                       float* const* ch, int numCh, int n, Fn&& process)
{
    for (int i = 0; i < n; ++i)
    {
        float frame[2] {};
        for (int c = 0; c < numCh; ++c) frame[c] = ch[c][i];
        align.process (frame, numCh);
        for (int c = 0; c < numCh; ++c) scratch[(size_t) c][(size_t) i] = frame[c];
    }

    auto& fade = fades[(size_t) module];
    auto& warm = warmUp[(size_t) module];
    if (fade.isOff (on))
    {
        warm = 0;
        for (int c = 0; c < numCh; ++c)
            std::copy_n (scratch[(size_t) c].data(), n, ch[c]);
        return;
    }

    const bool steady = fade.isSteadyOn (on);
    if (! steady && warm == 0)
    {
        os.reset();
        warm = 1;
    }

    process();

    if (steady)
        return;

    // the oversampling filters need a moment to fill before the fade may start
    const int fillTime = 1 + 3 * align.getDelay();
    for (int i = 0; i < n; ++i)
    {
        float a = 0.0f;
        if (on && warm < fillTime) ++warm;
        else a = fade.next (on);
        for (int c = 0; c < numCh; ++c)
        {
            const float dry = scratch[(size_t) c][(size_t) i];
            ch[c][i] = dry + a * (ch[c][i] - dry);
        }
    }
}

//==============================================================================
void OpenMasterProcessor::processTilt (float* const* ch, int numCh, int n)
{
    // first-order tilt EQ pivoting at 700 Hz, up to +/-3 dB at the extremes
    constexpr int step = 8;
    for (int start = 0; start < n; start += step)
    {
        const int end = juce::jmin (n, start + step);
        const float tone = smooth[SmTone].skip (end - start);
        if (! juce::exactlyEqual (tone, tiltCache))
        {
            tiltCache = tone;
            for (size_t c = 0; c < 2; ++c)
            {
                tiltLow[c].setup (sr, om::FirstOrderShelf::Type::low, 700.0f, -3.0f * tone);
                tiltHigh[c].setup (sr, om::FirstOrderShelf::Type::high, 700.0f, 3.0f * tone);
            }
        }
        for (int c = 0; c < numCh; ++c)
            for (int i = start; i < end; ++i)
                ch[c][i] = tiltHigh[(size_t) c].process (tiltLow[(size_t) c].process (ch[c][i]));
    }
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
    if (! lowCutFade.isOff (cur.lowCutActive))
    {
        const bool steady = lowCutFade.isSteadyOn (cur.lowCutActive);
        if (! steady)
            for (int c = 0; c < numCh; ++c)
                std::copy_n (ch[c], n, control[(size_t) c].data());
        eqLowCut.process (ch, numCh, n);
        if (! steady)
            for (int i = 0; i < n; ++i)
            {
                const float a = lowCutFade.next (cur.lowCutActive);
                for (int c = 0; c < numCh; ++c)
                {
                    const float dry = control[(size_t) c][(size_t) i];
                    ch[c][i] = dry + a * (ch[c][i] - dry);
                }
            }
    }
    eqLow.process (ch, numCh, n);
    eqMid.process (ch, numCh, n);
    eqHigh.process (ch, numCh, n);
    eqAir.process (ch, numCh, n);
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

        const float gr = comp.process (level, smooth[SmCompThr].getNextValue(), smooth[SmCompRatio].getNextValue());
        grSum += gr;
        const float g = dbToGain (gr + smooth[SmCompMakeup].getNextValue());
        const float mix = smooth[SmCompMix].getNextValue();
        for (int c = 0; c < numCh; ++c)
        {
            const float x = ch[c][i];
            ch[c][i] = x + mix * (x * g - x);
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

        const float ratio = smooth[SmMbRatio].getNextValue();
        float gains[3];
        for (int b = 0; b < 3; ++b)
        {
            float sq = 0.0f;
            for (int c = 0; c < numCh; ++c)
                sq += bands[b][c] * bands[b][c];
            const float level = mbDetector[(size_t) b].process (sq / (float) numCh) * 1.41421356f;
            const float gr = mbComp[(size_t) b].process (level, smooth[(size_t) (SmMbLow + b)].getNextValue(), ratio);
            grSum[b] += gr;
            gains[b] = dbToGain (gr);
        }

        for (int c = 0; c < numCh; ++c)
            ch[c][i] = bands[0][c] * gains[0] + bands[1][c] * gains[1] + bands[2][c] * gains[2];
    }
    for (int b = 0; b < 3; ++b)
        mbGrBlock[b] = (float) (grSum[b] / (double) n);
}

namespace
{
    // Antiderivative anti-aliasing: y = (F(u1) - F(u0)) / (u1 - u0). The averaged curve suppresses
    // the folded harmonics that a plain sample-by-sample curve would create.
    inline double logCosh (double u) noexcept
    {
        const double a = std::abs (u);
        return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994530942;
    }
}

void OpenMasterProcessor::processSaturation (float* const* ch, int numCh, int n)
{
    if (fades[ModSat].isOff (cur.satOn))
        satPrevIn.fill (0.0);

    oversampled (ModSat, cur.satOn, *satOs, satAlign, ch, numCh, n, [&]
    {
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
                ch[c][i] = satPre[(size_t) c].processSample (ch[c][i]);

        juce::dsp::AudioBlock<float> block (ch, (size_t) numCh, (size_t) n);
        auto up = satOs->processSamplesUp (block);
        const int factor = (int) up.getNumSamples() / n;

        for (int i = 0; i < n; ++i)
        {
            // Unity gain for small signals: quiet material passes clean, louder parts are rounded off.
            const double g = dbToGain (smooth[SmSatDrive].getNextValue());
            const double bias = smooth[SmSatWarmth].getNextValue() * 0.3;
            const double mix = smooth[SmSatMix].getNextValue();
            const double tb = std::tanh (bias);
            const double norm = 1.0 / (g * (1.0 - tb * tb));

            for (int c = 0; c < numCh; ++c)
            {
                float* d = up.getChannelPointer ((size_t) c) + i * factor;
                double x0 = satPrevIn[(size_t) c];
                for (int k = 0; k < factor; ++k)
                {
                    const double x1 = d[k];
                    const double u0 = g * x0 + bias, u1 = g * x1 + bias, du = u1 - u0;
                    const double t = std::abs (du) > 1.0e-5 ? (logCosh (u1) - logCosh (u0)) / du : std::tanh (0.5 * (u0 + u1));
                    const double dry = 0.5 * (x0 + x1); // same half-sample average as the wet path
                    d[k] = (float) (dry + mix * ((t - tb) * norm - dry));
                    x0 = x1;
                }
                satPrevIn[(size_t) c] = x0;
            }
        }

        satOs->processSamplesDown (block);

        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
                ch[c][i] = satDc[(size_t) c].process (satPost[(size_t) c].processSample (ch[c][i]));
    });
}

void OpenMasterProcessor::processStereo (float* const* ch, int, int n)
{
    for (int i = 0; i < n; ++i)
    {
        const float w = smooth[SmWidth].getNextValue();
        const float l = ch[0][i], r = ch[1][i];
        const float m = 0.5f * (l + r);
        const float side = 0.5f * (l - r);
        float s = side * w;
        // Widening leaves the low end where it is: bass that spreads out loses focus and mono compatibility.
        widenLow += widenCoef * (side - widenLow);
        if (w > 1.0f)
            s = side + (w - 1.0f) * (side - widenLow);
        if (! bassMonoFade.isOff (cur.bassMonoActive))
            s += bassMonoFade.next (cur.bassMonoActive) * (sideHighpass.processSample (0, s) - s);
        ch[0][i] = m + s;
        ch[1][i] = m - s;
    }
}

void OpenMasterProcessor::processClipper (float* const* ch, int numCh, int n)
{
    if (learnRunning.load())
        for (int c = 0; c < numCh; ++c)
            learnAcc->clipInPeak = juce::jmax (learnAcc->clipInPeak, juce::FloatVectorOperations::findMaximum (ch[c], n),
                                               -juce::FloatVectorOperations::findMinimum (ch[c], n));

    if (fades[ModClip].isOff (cur.clipOn))
        clipPrevIn.fill (0.0);

    oversampled (ModClip, cur.clipOn, *clipOs, clipAlign, ch, numCh, n, [&]
    {
        juce::dsp::AudioBlock<float> block (ch, (size_t) numCh, (size_t) n);
        auto up = clipOs->processSamplesUp (block);
        const int factor = (int) up.getNumSamples() / n;

        for (int i = 0; i < n; ++i)
        {
            const double drive = dbToGain (smooth[SmClipDrive].getNextValue());
            const double ceiling = dbToGain (smooth[SmClipCeil].getNextValue());
            const double knee = 0.75 * ceiling, range = ceiling - knee;

            // linear up to the knee, then a tanh shoulder that approaches the ceiling
            auto curve = [&] (double x)
            {
                const double a = std::abs (x);
                return a <= knee ? x : std::copysign (knee + range * std::tanh ((a - knee) / range), x);
            };
            auto integral = [&] (double x)
            {
                const double a = std::abs (x);
                return a <= knee ? 0.5 * x * x
                                 : 0.5 * knee * knee + knee * (a - knee) + range * range * logCosh ((a - knee) / range);
            };

            for (int c = 0; c < numCh; ++c)
            {
                float* d = up.getChannelPointer ((size_t) c) + i * factor;
                double x0 = clipPrevIn[(size_t) c];
                for (int k = 0; k < factor; ++k)
                {
                    const double raw1 = d[k];
                    const double u0 = x0 * drive, u1 = raw1 * drive, du = u1 - u0;
                    d[k] = (float) (std::abs (u0) <= knee && std::abs (u1) <= knee ? 0.5 * (u0 + u1)
                                    : std::abs (du) > 1.0e-5 ? (integral (u1) - integral (u0)) / du : curve (0.5 * (u0 + u1)));
                    x0 = raw1;
                }
                clipPrevIn[(size_t) c] = x0;
            }
        }

        clipOs->processSamplesDown (block);
    });
}

void OpenMasterProcessor::processLimiter (float* const* ch, int numCh, int n)
{
    for (int i = 0; i < n; ++i)
    {
        // switched off, the drive glides back to unity
        const float f = fades[ModLimit].next (cur.limOn);
        control[0][(size_t) i] = dbToGain (f * smooth[SmLimGain].getNextValue());
        control[1][(size_t) i] = smooth[SmLimCeil].getNextValue();
    }
    limiter.process (ch, numCh, n, cur.limOn, control[0].data(), control[1].data());
    limiterGrChunk = gainToDb (limiter.getAndResetMinGain());
    limiterGrBlock = juce::jmin (limiterGrBlock, limiterGrChunk);
}

//==============================================================================
void OpenMasterProcessor::resetStatsNow()
{
    inMeter.reset();
    outMeter.reset();
    truePeak.reset();
    monoLoss.reset();
    clipDetector.reset();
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

    for (int b = 0; b < 3; ++b)
        meters.monoLoss[(size_t) b] = monoLoss.getLossDb (b);
    meters.mixPeak = gainToDb (clipDetector.peak);
    meters.mixIntegrated = inMeter.integrated;
    meters.mixClips = clipDetector.count;

    meters.inPeakL = gainToDb (blockInPeak[0]);
    meters.inPeakR = gainToDb (blockInPeak[1]);
    meters.outPeakL = gainToDb (blockOutPeak[0]);
    meters.outPeakR = gainToDb (blockOutPeak[1]);

    meters.limiterGr = limiterGrHold;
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
    learnWarning = false;
    learnStaged = false;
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
    learnResult.inPeak = gainToDb (a.inPeak);
    learnResult.clipInPeak = gainToDb (a.clipInPeak);
    a.clipInPeak = 0.0f;
    learnResult.limGr = a.limCount > 0 ? (float) (a.limSum / a.limCount) : 0.0f;
    learnResult.compGr = a.compCount > 0 ? (float) (a.compSum / a.compCount) : 0.0f;
    for (int b = 0; b < 3; ++b)
        learnResult.mbGr[(size_t) b] = a.mbCount > 0 ? (float) (a.mbSum[b] / a.mbCount) : 0.0f;

    a.windowIn.reset();
    a.windowOut.reset();
    a.samples = 0;
    a.compSum = a.limSum = 0.0;
    a.compCount = a.mbCount = a.limCount = 0;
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

    // 0. Gain staging: a mix delivered very quiet or very hot is brought to a normal level first,
    //    so the compressor, saturation and clipper work in their intended range.
    if (! std::exchange (learnStaged, true))
    {
        constexpr float nominalPeak = -4.0f;
        const float now = raw.inGain->load(), wanted = juce::jlimit (-12.0f, 18.0f, nominalPeak - learnResult.inPeak.load());
        if (std::abs (learnResult.inPeak.load() + now - nominalPeak) > 4.0f)
        {
            setParameterValue ("inGain", 0.1f * std::round (wanted * 10.0f));
            learnMessage = "Input level set. Listening...";
            learnRunning = true;
            return;
        }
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
    const bool clipFirst = positionOf (order.load(), ModClip) < positionOf (order.load(), ModLimit);
    const float clipNow = clipFirst && raw.clipOn->load() >= 0.5f ? raw.clipDrive->load() : 0.0f;
    const float gainNow = raw.limGain->load() + clipNow + juce::jmin (0.0f, raw.outGain->load());

    // Limiting is non-linear (+1 dB drive gives less than +1 LU), so estimate the slope
    // from the previous pass (secant method) and step by error / slope.
    if (learnIteration > 0 && std::abs (gainNow - learnPrevGain) > 0.2f)
        learnSlope = juce::jlimit (0.25f, 1.0f, (current - learnPrevTransfer) / (gainNow - learnPrevGain));
    learnPrevGain = gainNow;
    learnPrevTransfer = current;
    float total = gainNow + juce::jlimit (-12.0f, 12.0f, 0.9f * error / learnSlope);

    // The honest limit of loudness is how hard the limiter has to work, not the position of a knob:
    // beyond about 6 dB of average reduction a mix loses its punch faster than it gains level.
    constexpr float maxAverageReduction = 6.0f;
    const float limiterWork = -learnResult.limGr.load();
    bool atLimit = false;
    if (error > 0.0f && total - gainNow > maxAverageReduction - limiterWork)
    {
        total = gainNow + juce::jmax (0.0f, maxAverageReduction - limiterWork);
        atLimit = limiterWork > maxAverageReduction - 0.5f;
    }

    // Loud targets are shared between two stages, the way mastering engineers do it: the clipper
    // shaves the shortest peaks and the limiter only has to hold the level.
    if (total >= 0.0f)
    {
        float clip = 0.0f;
        if (clipFirst)
        {
            const float peak = learnResult.clipInPeak.load();
            const float excess = peak + total - raw.limCeiling->load();     // peak reduction both stages must share
            const float shave = juce::jlimit (0.0f, 4.0f, 0.4f * (excess - 3.0f));
            if (shave > 0.3f)
                clip = juce::jlimit (0.0f, juce::jmin (12.0f, total), shave + raw.clipCeiling->load() - peak);
        }
        if (clip > 0.0f)
            setParameterValue ("clipOn", 1.0f);
        if (clip > 0.0f || clipNow > 0.0f)
            setParameterValue ("clipDrive", clip);

        atLimit = atLimit || total - clip > 17.9f;
        setParameterValue ("limOn", 1.0f);
        setParameterValue ("limGain", juce::jmin (18.0f, total - clip));
        setParameterValue ("outGain", 0.0f);
    }
    else
    {
        setParameterValue ("limGain", 0.0f);
        if (clipNow > 0.0f)
            setParameterValue ("clipDrive", 0.0f);
        setParameterValue ("outGain", juce::jmax (-24.0f, total));
    }

    ++learnIteration;
    learnProgress = juce::jmin (1.0f, (float) learnIteration / (float) learnMaxIterations);

    const bool converged = std::abs (error) < 0.3f && worstGrError < 0.4f;
    if ((learnIteration >= 3 && (converged || (atLimit && learnIteration >= 4))) || learnIteration >= learnMaxIterations)
    {
        learnState = LearnState::done;
        learnProgress = 1.0f;
        learnWarning = atLimit || limiterWork > 4.0f;
        if (atLimit)
            learnMessage = "Stopped at " + juce::String (songIn + current, 1) + " LUFS: louder would flatten this mix.";
        else if (limiterWork > 4.0f)
            learnMessage = "Done, but the limiter works hard (" + juce::String (limiterWork, 1) + " dB). A lower target is cleaner.";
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
    {
        // Comparing versions must not change how you listen or what you export to.
        auto copy = params.createCopy();
        for (auto* id : { "bypass", "lvlMatch", "dither" })
        {
            auto child = copy.getChildWithProperty ("id", id);
            if (! child.isValid())
            {
                child = juce::ValueTree ("PARAM");
                child.setProperty ("id", id, nullptr);
                copy.appendChild (child, nullptr);
            }
            child.setProperty ("value", getParameterValue (id), nullptr);
        }
        apvts.replaceState (copy);
    }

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

    // Every parameter gets its preset value or its default, set once, so nothing passes through
    // an in-between state while music is playing. Input trim and listening options stay.
    const auto& preset = list[(size_t) index];
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto id = rp->getParameterID();
            if (id == "inGain" || id == "lvlMatch" || id == "bypass" || id == "dither")
                continue;

            float value = rp->convertFrom0to1 (rp->getDefaultValue());
            for (const auto& [key, v] : preset.values)
                if (id == key)
                    value = v;
            if (id == "tgtLufs")    value = preset.targetLufs;
            if (id == "limCeiling") value = preset.ceiling;
            setParameterValue (id, value);
        }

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
    restartHistory();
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
    {
        const juce::ScopedLock sl (referenceLock);
        root.setProperty ("reference", referencePath, nullptr);
    }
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

    if (const auto path = root.getProperty ("reference").toString(); juce::File::isAbsolutePath (path))
        queueReference (path);
    else
        clearReference();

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
    restartHistory();
}

//==============================================================================
// Undo / redo: snapshots of the whole chain (parameters, module order, preset name)
void OpenMasterProcessor::restartHistory()
{
    history.clear();
    history.push_back (captureChain());
    historyPos = 0;
    gestures.changed = false;
}

void OpenMasterProcessor::storeHistoryStep()
{
    // wait for the end of a drag; while Learn is running, its whole run becomes one step
    if (gestures.open.load() > 0 || learnState == LearnState::listening)
        return;
    const bool orderChanged = historyPos >= 0 && history[(size_t) historyPos].getProperty ("order").toString() != juce::String ((juce::int64) order.load());
    if (! gestures.changed.exchange (false) && ! orderChanged)
        return;

    auto now = captureChain();
    if (historyPos >= 0 && now.isEquivalentTo (history[(size_t) historyPos]))
        return;

    history.resize ((size_t) historyPos + 1);
    history.push_back (now);
    if (history.size() > 100)
        history.erase (history.begin());
    historyPos = (int) history.size() - 1;
}

void OpenMasterProcessor::stepHistory (int delta)
{
    storeHistoryStep();
    const int target = historyPos + delta;
    if (! juce::isPositiveAndBelow (target, (int) history.size()))
        return;
    if (learnState == LearnState::listening)
        cancelLearn();
    historyPos = target;
    applyChain (history[(size_t) target]);
    gestures.changed = false;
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
