// Offline test runner for OpenMaster.
// Usage: OpenMasterTests [--snapshot path.png]

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <iostream>

#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
int failures = 0;

void check (bool condition, const juce::String& message)
{
    std::cout << (condition ? "  ok    " : "  FAIL  ") << message << std::endl;
    if (! condition)
        ++failures;
}

/** A crude "mix": kick, bass, hats and decorrelated noise pads. */
juce::AudioBuffer<float> makeMix (double sr, double seconds, int channels = 2)
{
    const int n = (int) (sr * seconds);
    juce::AudioBuffer<float> b (channels, n);
    juce::Random rnd (1234);
    float lpL = 0, lpR = 0;

    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr;
        const double beat = std::fmod (t, 0.5);
        const double hat = std::fmod (t, 0.25);
        const double pi2 = juce::MathConstants<double>::twoPi;

        const float kick = (float) (std::sin (pi2 * (45.0 * beat + 2.5 * (1.0 - std::exp (-beat * 40.0)))) * std::exp (-beat * 7.0) * 0.55);
        const float bass = (float) (0.18 * std::sin (pi2 * 82.41 * t) * (0.6 + 0.4 * std::sin (pi2 * 0.5 * t)));
        const float hats = (rnd.nextFloat() * 2.0f - 1.0f) * (float) (std::exp (-hat * 60.0) * 0.12);
        lpL += 0.05f * ((rnd.nextFloat() * 2.0f - 1.0f) - lpL);
        lpR += 0.05f * ((rnd.nextFloat() * 2.0f - 1.0f) - lpR);

        b.setSample (0, i, kick + bass + hats + lpL * 0.6f);
        if (channels > 1)
            b.setSample (1, i, kick + bass + hats * 0.8f + lpR * 0.6f);
    }
    return b;
}

/** Denser, more song-like material: kick, snare, hats, saw bass, detuned chords and a lead tone. */
juce::AudioBuffer<float> makeSong (double sr, double seconds, float peakDb = -1.0f)
{
    const int n = (int) (sr * seconds);
    const double pi2 = juce::MathConstants<double>::twoPi;
    juce::AudioBuffer<float> b (2, n);
    juce::Random r (5);
    double bassPhase = 0.0, chordPhase[8] {};
    float hatLp = 0, bassLp = 0, chordL = 0, chordR = 0;
    const double chord[4] { 220.0, 261.6, 329.6, 440.0 };
    for (int i = 0; i < n; ++i)
    {
        const double t = i / sr, beat = std::fmod (t, 0.5), bar = std::fmod (t, 2.0), sn = std::fmod (t + 0.5, 1.0), hat = std::fmod (t, 0.125);
        const double kick = std::sin (pi2 * (48.0 * beat + 3.2 * (1.0 - std::exp (-beat * 38.0)))) * std::exp (-beat * 8.0) * 0.75;
        const double snare = (r.nextFloat() * 2.0 - 1.0) * std::exp (-sn * 22.0) * 0.30 + std::sin (pi2 * 190.0 * sn) * std::exp (-sn * 30.0) * 0.3;
        const float noise = r.nextFloat() * 2.0f - 1.0f;
        hatLp += 0.5f * (noise - hatLp);
        const double hats = (noise - hatLp) * std::exp (-hat * 70.0) * 0.16;
        bassPhase += (bar < 1.0 ? 55.0 : 65.4) / sr;
        bassPhase -= std::floor (bassPhase);
        bassLp += 0.05f * ((float) (2.0 * bassPhase - 1.0) - bassLp);
        const double bass = bassLp * 0.42 * (1.0 - 0.6 * std::exp (-beat * 9.0));
        double l = 0.0, rr = 0.0;
        for (int k = 0; k < 4; ++k)
        {
            chordPhase[k] = std::fmod (chordPhase[k] + chord[k] * 1.003 / sr, 1.0);
            chordPhase[k + 4] = std::fmod (chordPhase[k + 4] + chord[k] * 0.997 / sr, 1.0);
            l += 2.0 * chordPhase[k] - 1.0;
            rr += 2.0 * chordPhase[k + 4] - 1.0;
        }
        chordL += 0.25f * ((float) l - chordL);
        chordR += 0.25f * ((float) rr - chordR);
        const double lead = std::sin (pi2 * 330.0 * t + 1.5 * std::sin (pi2 * 5.5 * t)) * 0.10 * (0.5 + 0.5 * std::sin (pi2 * 0.4 * t));
        b.setSample (0, i, (float) (kick + snare + hats + bass + chordL * 0.055 + lead));
        b.setSample (1, i, (float) (kick + snare * 0.8 + hats * 0.7 + bass + chordR * 0.055 + lead));
    }
    b.applyGain (om::dbToGain (peakDb) / b.getMagnitude (0, n));
    return b;
}

void process (OpenMasterProcessor& p, juce::AudioBuffer<float>& audio, int blockSize)
{
    juce::MidiBuffer midi;
    for (int start = 0; start < audio.getNumSamples(); start += blockSize)
    {
        const int len = juce::jmin (blockSize, audio.getNumSamples() - start);
        juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), audio.getNumChannels(), start, len);
        p.processBlock (block, midi);
    }
}

bool allFinite (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i)))
                return false;
    return true;
}

float peakOf (const juce::AudioBuffer<float>& b, int from = 0)
{
    float p = 0.0f;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = from; i < b.getNumSamples(); ++i)
            p = juce::jmax (p, std::abs (b.getSample (c, i)));
    return p;
}

void setParam (OpenMasterProcessor& p, const char* id, float value)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (value));
}

float getParam (OpenMasterProcessor& p, const char* id)
{
    return p.apvts.getRawParameterValue (id)->load();
}

std::unique_ptr<OpenMasterProcessor> makeProcessor (double sr, int block, int channels = 2)
{
    auto p = std::make_unique<OpenMasterProcessor>();
    if (channels == 1)
    {
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (juce::AudioChannelSet::mono());
        layout.outputBuses.add (juce::AudioChannelSet::mono());
        p->setBusesLayout (layout);
    }
    p->setRateAndBufferSizeDetails (sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

/** Processor with every module bypassed, so a single block can be measured. */
std::unique_ptr<OpenMasterProcessor> makeBare (double sr, int block)
{
    auto p = makeProcessor (sr, block);
    for (const char* id : { "eqOn", "compOn", "stOn", "limOn", "mbOn", "satOn", "clipOn", "gtOn", "rvOn" })
        setParam (*p, id, 0.0f);
    return p;
}

juce::AudioBuffer<float> makeSine (double sr, int n, double freq, float amp)
{
    juce::AudioBuffer<float> b (2, n);
    for (int i = 0; i < n; ++i)
    {
        const float v = amp * (float) std::sin (juce::MathConstants<double>::twoPi * freq * i / sr);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

/** Magnitude spectrum (Blackman-Harris) of channel 0 from `start`, 2^order points. */
std::vector<double> spectrum (const juce::AudioBuffer<float>& b, int start, int order)
{
    const int size = 1 << order;
    std::vector<float> data ((size_t) size * 2, 0.0f);
    for (int i = 0; i < size; ++i)
    {
        const double w = 0.35875 - 0.48829 * std::cos (juce::MathConstants<double>::twoPi * i / size)
                       + 0.14128 * std::cos (2.0 * juce::MathConstants<double>::twoPi * i / size)
                       - 0.01168 * std::cos (3.0 * juce::MathConstants<double>::twoPi * i / size);
        data[(size_t) i] = b.getSample (0, start + i) * (float) w;
    }
    juce::dsp::FFT fft (order);
    fft.performFrequencyOnlyForwardTransform (data.data());
    return std::vector<double> (data.begin(), data.begin() + size / 2);
}

/** Level in dB of a band of bins around `freq` (power sum). */
double bandDb (const std::vector<double>& mag, double sr, int order, double freq, int halfWidth = 4)
{
    const int centre = (int) std::round (freq * (1 << order) / sr);
    double p = 0.0;
    for (int k = juce::jmax (0, centre - halfWidth); k <= juce::jmin ((int) mag.size() - 1, centre + halfWidth); ++k)
        p += mag[(size_t) k] * mag[(size_t) k];
    return 10.0 * std::log10 (p + 1.0e-30);
}

/** Reference true peak: 16x linear-phase oversampling. */
double truePeakDb (const juce::AudioBuffer<float>& x)
{
    juce::dsp::Oversampling<float> os (2, 4, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true);
    os.initProcessing (512);
    juce::AudioBuffer<float> t (2, 512);
    float peak = 0.0f;
    for (int start = 0; start + 512 <= x.getNumSamples(); start += 512)
    {
        for (int c = 0; c < 2; ++c) t.copyFrom (c, 0, x, c, start, 512);
        juce::dsp::AudioBlock<float> block (t);
        auto up = os.processSamplesUp (block);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < (int) up.getNumSamples(); ++i)
                peak = juce::jmax (peak, std::abs (up.getSample (c, i)));
    }
    return 20.0 * std::log10 (peak + 1.0e-12);
}

/** Largest component below 20 kHz that is not a harmonic of f0, relative to the fundamental. */
double worstInharmonicDb (const char* module, const std::vector<std::pair<const char*, float>>& settings, double sr, double f0, float amp)
{
    const int order = 15, size = 1 << order;
    const int k0 = (int) std::round (f0 * size / sr);
    auto p = makeBare (sr, 512);
    setParam (*p, module, 1.0f);
    for (const auto& [id, v] : settings) setParam (*p, id, v);
    auto x = makeSine (sr, size + 24000, k0 * sr / size, amp);
    process (*p, x, 512);
    const auto mag = spectrum (x, 20000, order);
    double fund = 0.0, worst = 0.0;
    for (int k = 20; k < (int) (20000.0 * size / sr); ++k)
    {
        const int r = k % k0, distance = juce::jmin (r, k0 - r);
        if (std::abs (k - k0) <= 4) fund = juce::jmax (fund, mag[(size_t) k]);
        else if (distance > 5)      worst = juce::jmax (worst, mag[(size_t) k]);
    }
    return 20.0 * std::log10 (worst / fund + 1.0e-15);
}

double rmsDb (const juce::AudioBuffer<float>& b, int start, int len)
{
    double acc = 0.0;
    for (int i = start; i < start + len; ++i)
        acc += (double) b.getSample (0, i) * b.getSample (0, i);
    return 10.0 * std::log10 (acc / len + 1.0e-30);
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::String snapshotPath, dumpDir;
    for (int i = 1; i < argc - 1; ++i)
    {
        if (juce::String (argv[i]) == "--snapshot")
            snapshotPath = argv[i + 1];
        if (juce::String (argv[i]) == "--dump")
            dumpDir = argv[i + 1];
    }

    auto writeWav = [&dumpDir] (const juce::AudioBuffer<float>& b, double rate, const juce::String& name)
    {
        if (dumpDir.isEmpty())
            return;
        juce::File f = juce::File (dumpDir).getChildFile (name + ".wav");
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), rate, (unsigned) b.getNumChannels(), 32, {}, 0));
        if (w != nullptr)
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    };

    const double sr = 48000.0;
    const int block = 512;

    //==========================================================================
    std::cout << "Latency" << std::endl;
    {
        auto p = makeProcessor (sr, block);
        for (const char* id : { "eqOn", "compOn", "stOn", "limOn" })
            setParam (*p, id, 0.0f);

        // band-limited noise: the IIR oversamplers are not linear-phase, so a
        // low-frequency cross-correlation is the meaningful delay measurement
        juce::AudioBuffer<float> input (2, 24000);
        juce::Random rnd (7);
        float lp = 0.0f, lp2 = 0.0f;
        for (int i = 0; i < input.getNumSamples(); ++i)
        {
            lp += 0.02f * ((rnd.nextFloat() * 2.0f - 1.0f) - lp);
            lp2 += 0.02f * (lp - lp2);
            input.setSample (0, i, lp2 * 4.0f);
            input.setSample (1, i, lp2 * 4.0f);
        }
        juce::AudioBuffer<float> output (input);
        process (*p, output, block);

        int argmax = 0;
        double best = -1.0e9;
        for (int lag = 0; lag < 1200; ++lag)
        {
            double acc = 0.0;
            for (int i = 4000; i < 20000; ++i)
                acc += (double) input.getSample (0, i) * output.getSample (0, i + lag);
            if (acc > best) { best = acc; argmax = lag; }
        }

        const int measured = argmax;
        std::cout << "  reported " << p->getLatencySamples() << " samples, measured " << measured << std::endl;
        check (p->getLatencySamples() > 0, "latency is reported to the host");
        check (std::abs (measured - p->getLatencySamples()) <= 1, "measured delay matches reported latency");
    }

    //==========================================================================
    std::cout << "Presets on a 12 s test mix" << std::endl;
    const auto mix = makeMix (sr, 12.0);
    writeWav (mix, sr, "input");
    {
        juce::AudioBuffer<float> dry (mix);
        auto p = makeProcessor (sr, block);
        setParam (*p, "limOn", 0.0f);
        for (const char* id : { "eqOn", "compOn", "stOn" }) setParam (*p, id, 0.0f);
        process (*p, dry, block);
        std::cout << "  input:  " << juce::String (p->meters.integrated.load(), 1) << " LUFS-I, TP "
                  << juce::String (p->meters.truePeak.load(), 1) << " dBTP" << std::endl;
    }

    for (int i = 0; i < (int) om::presets().size(); ++i)
    {
        auto p = makeProcessor (sr, block);
        p->applyPreset (i);
        juce::AudioBuffer<float> audio (mix);
        process (*p, audio, block);
        writeWav (audio, sr, "preset" + juce::String (i));

        const float ceiling = om::dbToGain (getParam (*p, "limCeiling"));
        const float peak = peakOf (audio);
        std::cout << "  " << juce::String (om::presets()[(size_t) i].name).paddedRight (' ', 30)
                  << juce::String (p->meters.integrated.load(), 1) << " LUFS-I  TP " << juce::String (p->meters.truePeak.load(), 1)
                  << " dBTP  PLR " << juce::String (p->meters.plr.load(), 1) << "  LRA " << juce::String (p->meters.lra.load(), 1)
                  << "  width " << juce::roundToInt (p->meters.width.load()) << "%"
                  << std::endl;

        check (allFinite (audio), "  output is finite");
        check (peak <= ceiling + 1.0e-5f, "  sample peak " + juce::String (om::gainToDb (peak), 2) + " dB <= ceiling " + juce::String (om::gainToDb (ceiling), 2));
        check (p->meters.truePeak.load() <= om::gainToDb (ceiling) + 0.3f, "  true peak within 0.3 dB of the ceiling");
    }

    //==========================================================================
    std::cout << "Robustness" << std::endl;
    {
        auto p = makeProcessor (sr, block);
        p->applyPreset (2);
        juce::AudioBuffer<float> audio (mix);
        process (*p, audio, 1777); // larger than the prepared block size
        const float ceil = om::dbToGain (getParam (*p, "limCeiling")) + 1.0e-5f;
        check (allFinite (audio) && peakOf (audio) <= ceil, "blocks larger than prepared size are chunked");

        juce::AudioBuffer<float> silence (2, 48000);
        silence.clear();
        process (*p, silence, 333);
        check (allFinite (silence), "silence stays finite");

        juce::AudioBuffer<float> hot (mix);
        hot.applyGain (8.0f); // +18 dB, heavily clipped input
        process (*p, hot, block);
        check (allFinite (hot) && peakOf (hot) <= ceil, "+18 dB overload is held at the ceiling");
    }
    {
        auto p = makeProcessor (44100.0, 256, 1);
        p->applyPreset (3);
        auto mono = makeMix (44100.0, 4.0, 1);
        process (*p, mono, 256);
        check (allFinite (mono) && peakOf (mono) <= om::dbToGain (getParam (*p, "limCeiling")) + 1.0e-5f, "mono layout at 44.1 kHz");
    }
    {
        auto p = makeProcessor (96000.0, 1024);
        p->applyPreset (2);
        auto hi = makeMix (96000.0, 4.0);
        process (*p, hi, 1024);
        check (allFinite (hi) && peakOf (hi) <= om::dbToGain (getParam (*p, "limCeiling")) + 1.0e-5f, "96 kHz");
    }

    {
        // random settings, module orders, versions, sample rates and buffer sizes
        bool finite = true, bounded = true;
        juce::Random r (99);
        for (const auto& [rate, size] : { std::pair<double, int> { 44100.0, 1024 }, { 88200.0, 32 }, { 192000.0, 441 } })
        {
            auto p = makeProcessor (rate, size);
            const auto song = makeSong (rate, 4.0);
            juce::MidiBuffer midi;
            auto x = song;
            int k = 0;
            for (int start = 0; start < x.getNumSamples();)
            {
                if (++k % 9 == 0)
                    for (int n = 0; n < 4; ++n)
                    {
                        auto* param = p->getParameters()[r.nextInt (p->getParameters().size())];
                        param->setValueNotifyingHost (r.nextFloat());
                    }
                if (k % 50 == 0) p->moveModuleTo (r.nextInt (om::NumModules), r.nextInt (om::NumModules));
                if (k % 170 == 0) p->switchToSlot (r.nextInt (6));
                if (k % 230 == 0) p->reset();
                if (k % 300 == 0) p->undo();
                const int len = juce::jmin (1 + r.nextInt (size * 2), x.getNumSamples() - start);
                juce::AudioBuffer<float> b (x.getArrayOfWritePointers(), 2, start, len);
                p->processBlock (b, midi);
                start += len;
            }
            finite = finite && allFinite (x);
            bounded = bounded && peakOf (x) < 60.0f;
        }
        check (finite && bounded, "random settings, orders, versions and buffer sizes stay stable");
    }

    //==========================================================================
    std::cout << "Level Match" << std::endl;
    {
        auto p = makeProcessor (sr, block);
        p->applyPreset (2);
        setParam (*p, "limGain", 8.0f);
        setParam (*p, "lvlMatch", 1.0f);
        juce::AudioBuffer<float> audio (mix);
        process (*p, audio, block);
        const float lm = p->meters.levelMatchDb.load();
        std::cout << "  compensation " << juce::String (lm, 1) << " dB" << std::endl;
        check (lm < -2.0f, "louder master is turned down for comparison");
    }


    //==========================================================================
    std::cout << "Learn (auto thresholds + loudness to target)" << std::endl;
    for (const char* name : { "Pop - Bright & Wide", "Acoustic / Singer-Songwriter", "Classical / Orchestral", "Broadcast EBU R128", "EDM / Festival" })
    {
        int index = -1;
        for (int i = 0; i < (int) om::presets().size(); ++i)
            if (juce::String (om::presets()[(size_t) i].name) == name)
                index = i;

        auto p = makeProcessor (sr, block);
        p->applyPreset (index);
        p->startLearn();

        int seconds = 0;
        while (p->getLearnState() == OpenMasterProcessor::LearnState::listening && seconds < 240)
        {
            juce::AudioBuffer<float> second (2, (int) sr);
            const int offset = (int) ((seconds % 11) * sr);
            for (int c = 0; c < 2; ++c)
                second.copyFrom (c, 0, mix, c, offset, (int) sr);
            process (*p, second, block);
            p->learnTick();
            ++seconds;
        }

        p->requestStatsReset();
        juce::AudioBuffer<float> audio (mix);
        process (*p, audio, block);

        const float target = getParam (*p, "tgtLufs");
        const float lufs = p->meters.integrated.load();
        const float tp = p->meters.truePeak.load();
        const float ceilingDb = getParam (*p, "limCeiling");
        std::cout << "  " << juce::String (name).paddedRight (' ', 30) << "learned in " << seconds << " s: "
                  << juce::String (lufs, 1) << " LUFS (target " << juce::String (target, 1) << "), TP " << juce::String (tp, 1)
                  << " dBTP, comp thr " << juce::String (getParam (*p, "compThresh"), 1) << " dB, limiter +"
                  << juce::String (getParam (*p, "limGain"), 1) << " dB, out " << juce::String (getParam (*p, "outGain"), 1) << " dB" << std::endl;
        check (p->getLearnState() == OpenMasterProcessor::LearnState::done, "  learn finished");
        const bool atLimit = p->isLearnWarning();
        if (atLimit)
            std::cout << "  note: " << p->getLearnMessage() << std::endl;
        check (std::abs (lufs - target) <= 1.0f || (atLimit && p->getLearnMessage().contains ("Stopped")),
               "  within 1 LU of the target (or reports the limiter limit)");
        check (tp <= ceilingDb + 0.3f, "  true peak within 0.3 dB of the ceiling");
    }

    {
        // ---- the same song delivered 12 dB quieter must end up at the same loudness
        float result[2] {};
        for (int k = 0; k < 2; ++k)
        {
            auto p = makeProcessor (sr, block);
            p->applyPreset (5);
            p->startLearn();
            const auto song = makeSong (sr, 12.0, k == 0 ? -3.0f : -15.0f);
            juce::MidiBuffer midi;
            for (int pass = 0; pass < 8 && p->getLearnState() == OpenMasterProcessor::LearnState::listening; ++pass)
            {
                juce::AudioBuffer<float> a (song);
                for (int start = 0; start < a.getNumSamples(); start += block)
                {
                    juce::AudioBuffer<float> b (a.getArrayOfWritePointers(), 2, start, juce::jmin (block, a.getNumSamples() - start));
                    p->processBlock (b, midi);
                    p->learnTick();
                }
            }
            p->requestStatsReset();
            juce::AudioBuffer<float> a (song);
            process (*p, a, block);
            result[k] = p->meters.integrated.load();
            std::cout << "  song at " << (k == 0 ? "-3" : "-15") << " dBFS peak: " << juce::String (result[k], 1) << " LUFS, TP " << juce::String (p->meters.truePeak.load(), 1)
                      << ", in " << juce::String (getParam (*p, "inGain"), 1) << ", clip " << juce::String (getParam (*p, "clipOn") > 0.5f ? getParam (*p, "clipDrive") : 0.0f, 1)
                      << ", lim " << juce::String (getParam (*p, "limGain"), 1) << "  \"" << p->getLearnMessage() << "\"" << std::endl;
        }
        check (std::abs (result[0] - result[1]) < 0.7f, "a quiet mix reaches the same loudness as a hot one");
    }

    //==========================================================================
    std::cout << "Measurements (per block)" << std::endl;
    {
        // ---- Saturation: aliasing at high drive (5 kHz: aliases fall between the harmonics)
        auto p = makeBare (sr, block);
        setParam (*p, "satOn", 1.0f);
        setParam (*p, "satDrive", 12.0f);
        setParam (*p, "satMix", 100.0f);
        auto x = makeSine (sr, 48000, 5000.0, 0.5f);
        process (*p, x, block);
        const int order = 15;
        const auto mag = spectrum (x, 12000, order);
        const double fund = bandDb (mag, sr, order, 5000.0);
        double worstFreq = 0.0, worstAlias = -300.0, h3 = bandDb (mag, sr, order, 15000.0) - fund;
        for (int k = 5; k <= 40; ++k)
        {
            double f = std::fmod (5000.0 * k, sr);
            if (f > sr * 0.5) f = sr - f;
            if (std::abs (std::fmod (f, 5000.0)) < 300.0 || std::abs (std::fmod (f, 5000.0) - 5000.0) < 300.0 || f < 100.0 || f > 20000.0) // only the audible band
                continue;
            const double lvl = bandDb (mag, sr, order, f) - fund;
            if (lvl > worstAlias) worstFreq = f;
            worstAlias = juce::jmax (worstAlias, lvl);
        }
        std::cout << "  saturation 5 kHz @ +12 dB drive: 3rd harmonic " << juce::String (h3, 1)
                  << " dB, worst alias " << juce::String (worstAlias, 1) << " dB at " << juce::roundToInt (worstFreq) << " Hz" << std::endl;
        check (worstAlias < -70.0, "saturation aliasing in the audible band below -70 dB");
    }
    {
        // ---- Saturation: quiet material passes at unity and clean
        auto p = makeBare (sr, block);
        setParam (*p, "satOn", 1.0f);
        setParam (*p, "satDrive", 12.0f);
        setParam (*p, "satMix", 100.0f);
        auto x = makeSine (sr, 48000, 1000.0, om::dbToGain (-30.0f));
        process (*p, x, block);
        const int order = 15;
        const auto mag = spectrum (x, 12000, order);
        const double fund = bandDb (mag, sr, order, 1000.0);
        const double thd = 10.0 * std::log10 (std::pow (10.0, (bandDb (mag, sr, order, 2000.0) - fund) / 10.0)
                                            + std::pow (10.0, (bandDb (mag, sr, order, 3000.0) - fund) / 10.0));
        const double gain = rmsDb (x, 12000, 24000) - (-30.0 - 3.0103);
        std::cout << "  saturation -30 dBFS: gain " << juce::String (gain, 2) << " dB, THD " << juce::String (thd, 1) << " dB" << std::endl;
        check (std::abs (gain) < 0.3, "saturation is unity gain on quiet material");
        check (thd < -45.0, "saturation is clean on quiet material");
    }
    {
        // ---- Tone: first-order tilt, +/-3 dB at the extremes, pivot near 700 Hz
        double r[3] {};
        const double freqs[3] { 30.0, 700.0, 16000.0 };
        for (int k = 0; k < 3; ++k)
        {
            auto p = makeBare (sr, block);
            setParam (*p, "mTone", 100.0f);
            auto x = makeSine (sr, 48000, freqs[k], 0.1f);
            process (*p, x, block);
            r[k] = rmsDb (x, 24000, 19200) - (20.0 * std::log10 (0.1) - 3.0103);
        }
        std::cout << "  tone +100: 30 Hz " << juce::String (r[0], 2) << " dB, 700 Hz " << juce::String (r[1], 2)
                  << " dB, 16 kHz " << juce::String (r[2], 2) << " dB" << std::endl;
        check (r[0] < -2.4 && r[0] > -3.1 && r[2] > 2.4 && r[2] < 3.1 && std::abs (r[1]) < 0.6, "tone tilts +/-3 dB around 700 Hz");
    }
    {
        // ---- Punch: the boost must land on the attack itself (look-ahead), sustain untouched
        auto burst = [&] ()
        {
            juce::AudioBuffer<float> b (2, 48000);
            b.clear();
            for (int i = 0; i < 14400; ++i) // 300 ms tone from 0.25 s
            {
                const float v = 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / sr);
                b.setSample (0, 12000 + i, v);
                b.setSample (1, 12000 + i, v);
            }
            return b;
        };
        double onset[3] {}, early[3] {}, sustain[3] {};
        const float amounts[3] { 0.0f, 100.0f, -100.0f };
        int lat = 0;
        for (int k = 0; k < 3; ++k)
        {
            auto p = makeBare (sr, block);
            setParam (*p, "mPunch", amounts[k]);
            auto x = burst();
            process (*p, x, block);
            lat = p->getLatencySamples();
            const int on = 12000 + lat;
            early[k] = rmsDb (x, on, 48);        // first 1 ms
            onset[k] = rmsDb (x, on, 480);       // first 10 ms
            sustain[k] = rmsDb (x, on + 9600, 4000);
        }
        std::cout << "  punch +100: first 1 ms " << juce::String (early[1] - early[0], 1) << " dB, first 10 ms "
                  << juce::String (onset[1] - onset[0], 1) << " dB, sustain " << juce::String (sustain[1] - sustain[0], 2) << " dB" << std::endl;
        std::cout << "  punch -100: first 10 ms " << juce::String (onset[2] - onset[0], 1) << " dB, sustain "
                  << juce::String (sustain[2] - sustain[0], 2) << " dB" << std::endl;
        check (early[1] - early[0] > 1.5, "punch boost starts on the first millisecond of the attack");
        check (onset[1] - onset[0] > 2.5 && onset[2] - onset[0] < -2.5, "punch shapes the attack by several dB");
        check (std::abs (sustain[1] - sustain[0]) < 0.5 && std::abs (sustain[2] - sustain[0]) < 0.5, "punch leaves the sustain alone");
    }
    {
        // ---- Compressor side-chain HPF: a loud sub must not drive the compressor
        double gr[2] {};
        const float hpf[2] { 20.0f, 200.0f };
        for (int k = 0; k < 2; ++k)
        {
            auto p = makeBare (sr, block);
            setParam (*p, "compOn", 1.0f);
            setParam (*p, "compThresh", -24.0f);
            setParam (*p, "compRatio", 4.0f);
            setParam (*p, "compScHpf", hpf[k]);
            auto x = makeSine (sr, 48000, 40.0, 0.5f);
            auto hi = makeSine (sr, 48000, 1000.0, 0.03f);
            for (int c = 0; c < 2; ++c)
                x.addFrom (c, 0, hi, c, 0, x.getNumSamples());
            auto ref = x;
            process (*p, x, block);
            gr[k] = rmsDb (ref, 24000, 19200) - rmsDb (x, 24000 + p->getLatencySamples(), 19200);
        }
        std::cout << "  comp with a 40 Hz sub: GR " << juce::String (gr[0], 1) << " dB (SC HPF 20 Hz), "
                  << juce::String (gr[1], 1) << " dB (SC HPF 200 Hz)" << std::endl;
        check (gr[0] > 3.0 && gr[1] < 1.0, "side-chain HPF stops the sub from pumping the compressor");
    }
    {
        // ---- Limiter: dense material is levelled, not modulated (no pumping / wobble)
        auto p = makeBare (sr, block);
        setParam (*p, "limOn", 1.0f);
        setParam (*p, "limGain", 8.0f);
        setParam (*p, "limRelease", 60.0f);
        auto x = makeSine (sr, 96000, 80.0, 0.7f);
        process (*p, x, block);
        const int order = 15;
        const auto mag = spectrum (x, 48000, order);
        const double fund = bandDb (mag, sr, order, 80.0);
        double thd = 0.0;
        for (int h = 2; h <= 10; ++h)
            thd += std::pow (10.0, (bandDb (mag, sr, order, 80.0 * h) - fund) / 10.0);
        thd = 10.0 * std::log10 (thd + 1.0e-30);
        std::cout << "  limiter, 80 Hz sine 8 dB into it (60 ms release): THD " << juce::String (thd, 1) << " dB" << std::endl;
        check (thd < -40.0, "limiter does not distort steady bass");
    }
    {
        // ---- Limiter: a pad under a loud kick should not swing back and forth
        auto p = makeBare (sr, block);
        setParam (*p, "limOn", 1.0f);
        setParam (*p, "limGain", 8.0f);
        setParam (*p, "limRelease", 100.0f);
        const int n = 48000 * 6;
        juce::AudioBuffer<float> x (2, n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr, beat = std::fmod (t, 0.5);
            const float kick = (float) (std::sin (juce::MathConstants<double>::twoPi * (50.0 * beat)) * std::exp (-beat * 12.0) * 0.7);
            const float pad = 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 2000.0 * t);
            x.setSample (0, i, kick + pad);
            x.setSample (1, i, kick + pad);
        }
        process (*p, x, block);
        // demodulate the 2 kHz pad to follow the limiter gain
        std::vector<double> env ((size_t) n, 0.0);
        double iAcc = 0, qAcc = 0;
        const double a = std::exp (-1.0 / (0.005 * sr));
        for (int i = 0; i < n; ++i)
        {
            const double ph = juce::MathConstants<double>::twoPi * 2000.0 * i / sr;
            iAcc = a * iAcc + (1 - a) * x.getSample (0, i) * std::sin (ph);
            qAcc = a * qAcc + (1 - a) * x.getSample (0, i) * std::cos (ph);
            env[(size_t) i] = 20.0 * std::log10 (2.0 * std::sqrt (iAcc * iAcc + qAcc * qAcc) + 1e-12);
        }
        // between kicks the pad should settle and stay put (no long, wobbling recovery)
        const int lat = p->getLatencySamples();
        double dip = 0.0, tailMove = 0.0;
        for (int beat = 6; beat < 11; ++beat)
        {
            const int start = beat * 24000 + lat;
            double lo = 1e9, top = -1e9;
            for (int i = start; i < start + 24000; ++i)
            {
                lo = juce::jmin (lo, env[(size_t) i]);
                top = juce::jmax (top, env[(size_t) i]);
            }
            dip = juce::jmax (dip, top - lo);
            tailMove = juce::jmax (tailMove, std::abs (env[(size_t) start + 21000] - env[(size_t) start + 14400])); // 300 ms vs 437 ms
        }
        std::cout << "  limiter, pad under a kick (+8 dB): duck " << juce::String (dip, 1)
                  << " dB, tail still moving " << juce::String (tailMove, 2) << " dB" << std::endl;
        check (tailMove < 1.0, "limiter tail settles between kicks (no wobble)");
    }

    {
        // ---- CPU: every module on, 12 s of audio
        auto p = makeProcessor (sr, block);
        for (const char* id : { "gtOn", "eqOn", "compOn", "mbOn", "satOn", "rvOn", "stOn", "clipOn", "limOn" })
            setParam (*p, id, 1.0f);
        setParam (*p, "mPunch", 50.0f);
        setParam (*p, "mTone", 30.0f);
        juce::AudioBuffer<float> audio (mix);
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        process (*p, audio, block);
        const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
        std::cout << "  CPU, all modules on: " << juce::String (100.0 * ms / 12000.0, 1) << " % of one core" << std::endl;
        check (ms < 12000.0 * 0.25, "runs well under real time");
    }

    //==========================================================================
    std::cout << "Professional checks" << std::endl;
    {
        // ---- loudness meter against the EBU Tech 3341 test signals (tolerance +/-0.1 LU)
        using Segments = std::vector<std::pair<double, double>>;
        auto measure = [] (const Segments& segments, float& maxS)
        {
            om::LoudnessMeter m;
            m.prepare (48000.0);
            double phase = 0.0;
            maxS = -100.0f;
            for (const auto& [seconds, level] : segments)
            {
                const int n = (int) std::round (seconds * 48000.0);
                auto b = juce::AudioBuffer<float> (2, n);
                for (int i = 0; i < n; ++i, phase += juce::MathConstants<double>::twoPi * 1000.0 / 48000.0)
                {
                    const float v = (float) (std::pow (10.0, level / 20.0) * std::sin (phase));
                    b.setSample (0, i, v);
                    b.setSample (1, i, v);
                }
                m.process (b.getArrayOfReadPointers(), 2, n);
                maxS = juce::jmax (maxS, m.shortTerm);
            }
            return m;
        };
        float s = 0.0f;
        const auto t1 = measure ({ { 20, -23 } }, s);
        const auto t2 = measure ({ { 20, -33 } }, s);
        const auto t3 = measure ({ { 10, -36 }, { 60, -23 }, { 10, -36 } }, s);
        const auto t4 = measure ({ { 10, -72 }, { 10, -36 }, { 60, -23 }, { 10, -36 }, { 10, -72 } }, s);
        const auto t5 = measure ({ { 20, -26 }, { 20.1, -20 }, { 20, -26 } }, s);
        Segments pairs;
        for (int i = 0; i < 5; ++i) { pairs.push_back ({ 1.34, -20 }); pairs.push_back ({ 1.66, -30 }); }
        const auto t9 = measure (pairs, s);
        auto near = [] (float v, float ref) { return std::abs (v - ref) <= 0.1f; };
        std::cout << "  EBU 3341: " << juce::String (t1.integrated, 2) << "  " << juce::String (t2.integrated, 2) << "  " << juce::String (t3.integrated, 2)
                  << "  " << juce::String (t4.integrated, 2) << "  " << juce::String (t5.integrated, 2) << "  S " << juce::String (t9.shortTerm, 2) << std::endl;
        check (near (t1.integrated, -23) && near (t1.momentary, -23) && near (t1.shortTerm, -23) && near (t2.integrated, -33)
               && near (t3.integrated, -23) && near (t4.integrated, -23) && near (t5.integrated, -23) && near (t9.shortTerm, -23),
               "loudness meter passes EBU Tech 3341 cases 1-5 and 9");

        auto tp = [] (double cycles, double phaseDeg, float amp)
        {
            om::TruePeakMeter m;
            m.prepare (512);
            juce::AudioBuffer<float> b (2, 48128);
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                const float v = (float) (amp * juce::jmin (1.0, i / 480.0) * std::sin (juce::MathConstants<double>::twoPi * (cycles * i + phaseDeg / 360.0)));
                b.setSample (0, i, v);
                b.setSample (1, i, v);
            }
            for (int i = 0; i < b.getNumSamples(); i += 512)
            {
                const float* c[2] { b.getReadPointer (0, i), b.getReadPointer (1, i) };
                m.process (c, 2, 512);
            }
            return om::gainToDb (m.maxPeak);
        };
        auto tpOk = [] (float v, float ref) { return v <= ref + 0.2f && v >= ref - 0.4f; };
        check (tpOk (tp (0.25, 0, 0.5f), -6) && tpOk (tp (0.25, 45, 0.5f), -6) && tpOk (tp (1.0 / 6.0, 60, 0.5f), -6)
               && tpOk (tp (0.125, 67.5, 0.5f), -6) && tpOk (tp (0.25, 45, 1.41f), 3), "true-peak meter passes EBU Tech 3341 cases 15-19");
    }
    {
        // ---- transparency: nothing switched on = the input, sample for sample; same for Bypass
        for (const bool bypass : { false, true })
        {
            auto p = bypass ? makeProcessor (sr, block) : makeBare (sr, block);
            if (bypass) { p->applyPreset (2); setParam (*p, "limGain", 8.0f); setParam (*p, "bypass", 1.0f); }
            auto x = makeSong (sr, 3.0);
            const auto ref = x;
            process (*p, x, block);
            const int lat = p->getLatencySamples();
            float worst = 0.0f;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < x.getNumSamples() - lat; ++i)
                    worst = juce::jmax (worst, std::abs (x.getSample (c, i + lat) - ref.getSample (c, i)));
            check (worst == 0.0f, bypass ? "bypass is the untouched input, aligned with the reported latency" : "an empty chain is bit-transparent");
        }
    }
    {
        // ---- aliasing over the whole range, hard drive
        for (const double rate : { 44100.0, 48000.0 })
        {
            double sat = -300.0, clip = -300.0;
            for (double f = 500.0; f < 16000.0; f *= 1.25)
            {
                sat  = juce::jmax (sat,  worstInharmonicDb ("satOn",  { { "satDrive", 12.0f }, { "satMix", 100.0f } }, rate, f, 0.7f));
                clip = juce::jmax (clip, worstInharmonicDb ("clipOn", { { "clipDrive", 6.0f }, { "clipCeiling", -1.0f } }, rate, f, 0.9f));
            }
            std::cout << "  aliasing sweep at " << rate << " Hz: saturation " << juce::String (sat, 1) << " dB, clipper " << juce::String (clip, 1) << " dB" << std::endl;
            check (sat < -80.0 && clip < -80.0, "no audible aliasing at any frequency");
        }
    }
    {
        // ---- limiter ceiling on hostile material, checked with a separate 16x meter
        double worst = -100.0;
        for (int style = 0; style < 3; ++style)
            for (int material = 0; material < 2; ++material)
            {
                auto p = makeBare (sr, block);
                setParam (*p, "limOn", 1.0f);
                setParam (*p, "limGain", 12.0f);
                setParam (*p, "limStyle", (float) style);
                auto x = makeSong (sr, 5.0);
                if (material == 1)
                {
                    juce::Random r (3);
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < x.getNumSamples(); ++i)
                            x.setSample (c, i, (r.nextFloat() * 2.0f - 1.0f) * 0.7f * (0.5f + 0.5f * (float) std::sin (i * 0.0004)));
                }
                process (*p, x, block);
                worst = juce::jmax (worst, truePeakDb (x));
            }
        std::cout << "  limiter +12 dB, all styles, song and white noise: worst true peak " << juce::String (worst, 2) << " dBTP (ceiling -1)" << std::endl;
        check (worst < -0.8, "true peak holds within 0.2 dB of the ceiling, even on white noise");
    }
    {
        // ---- controls and switches do not click
        struct Jump { const char* id; const char* module; float from, to; };
        double worst = -200.0;
        juce::String worstId;
        for (const auto& j : std::vector<Jump> { { "limGain", "limOn", 0, 6 }, { "eqLowGain", "eqOn", 0, 6 }, { "eqHighGain", "eqOn", -6, 6 }, { "eqLowCut", "eqOn", 10, 60 },
                                                 { "compMakeup", "compOn", 0, 6 }, { "compThresh", "compOn", 0, -30 }, { "satDrive", "satOn", 0, 12 }, { "clipDrive", "clipOn", 0, 6 },
                                                 { "inGain", "eqOn", 0, 6 }, { "mTone", "eqOn", -100, 100 }, { "stWidth", "stOn", 100, 0 }, { "stBassMono", "stOn", 20, 200 },
                                                 { "compOn", "eqOn", 0, 1 }, { "satOn", "eqOn", 0, 1 }, { "clipOn", "eqOn", 0, 1 }, { "mbOn", "eqOn", 0, 1 }, { "rvOn", "eqOn", 0, 1 },
                                                 { "bypass", "limOn", 0, 1 }, { "eqHighType", "eqOn", 0, 1 }, { "limStyle", "limOn", 0, 2 } })
        {
            auto p = makeBare (sr, 256);
            setParam (*p, j.module, 1.0f);
            setParam (*p, "compThresh", -30.0f);
            setParam (*p, "satDrive", 9.0f);
            setParam (*p, "clipDrive", 6.0f);
            if (juce::String (j.id) == "eqHighType") setParam (*p, "eqHighGain", 6.0f);
            if (juce::String (j.id) != "limGain") setParam (*p, "limGain", 5.0f);
            setParam (*p, j.id, j.from);
            auto x = makeSine (sr, 48000, 100.0, 0.4f);
            x.applyGain (1, 0, x.getNumSamples(), 0.5f);
            juce::MidiBuffer midi;
            for (int start = 0, k = 0; start < x.getNumSamples(); start += 256, ++k)
            {
                if (k == 100) setParam (*p, j.id, j.to);
                juce::AudioBuffer<float> b (x.getArrayOfWritePointers(), 2, start, juce::jmin (256, x.getNumSamples() - start));
                p->processBlock (b, midi);
            }
            // third difference: a click has energy where a 100 Hz sine has none
            double click = 0.0;
            for (int i = 25600; i < 36000; ++i)
                click = juce::jmax (click, (double) std::abs (x.getSample (0, i) - 3 * x.getSample (0, i - 1) + 3 * x.getSample (0, i - 2) - x.getSample (0, i - 3)));
            const double db = 20.0 * std::log10 (click + 1.0e-12);
            if (db > -65.0) std::cout << "    " << j.id << " " << juce::String (db, 1) << " dB" << std::endl;
            if (db > worst) { worst = db; worstId = j.id; }
        }
        std::cout << "  sudden jumps of 20 controls and switches: worst click " << juce::String (worst, 1) << " dB (" << worstId << ")" << std::endl;
        check (worst < -55.0, "knobs, switches and automation do not click");
    }
    {
        // ---- EQ keeps its analogue shape near Nyquist at 44.1 kHz
        const double rate = 44100.0;
        double shelfError = 0.0, bellError = 0.0;
        for (const double gain : { 6.0, -6.0 })
            for (double f = 1000.0; f < 20000.0; f *= 1.05)
            {
                const double A = std::pow (10.0, gain / 40.0);
                {
                    const std::complex<double> s (0.0, f / 10000.0);
                    const auto h = A * (A * s * s + std::sqrt (A) * std::sqrt (2.0) * s + 1.0) / (s * s + std::sqrt (A) * std::sqrt (2.0) * s + A);
                    shelfError = juce::jmax (shelfError, std::abs (om::eq::highShelf (rate, 10000.0, gain).magnitudeDb (f, rate) - 20.0 * std::log10 (std::abs (h))));
                }
                {
                    const std::complex<double> s (0.0, f / 8000.0);
                    const auto h = (s * s + s * A / 0.7 + 1.0) / (s * s + s / (A * 0.7) + 1.0);
                    bellError = juce::jmax (bellError, std::abs (om::eq::bell (rate, 8000.0, 0.7, gain).magnitudeDb (f, rate) - 20.0 * std::log10 (std::abs (h))));
                }
            }
        std::cout << "  EQ vs analogue at 44.1 kHz: shelf 10 kHz +/-" << juce::String (shelfError, 2) << " dB, bell 8 kHz +/-" << juce::String (bellError, 2) << " dB" << std::endl;
        check (shelfError < 0.3 && bellError < 0.8, "EQ curves match the analogue prototypes up to 20 kHz");
    }
    {
        // ---- buffer size must not change the sound
        juce::AudioBuffer<float> a = makeSong (sr, 4.0), b (a);
        for (auto [buffer, size] : { std::pair<juce::AudioBuffer<float>*, int> { &a, 512 }, { &b, 64 } })
        {
            auto p = makeProcessor (sr, size);
            p->applyPreset (2);
            setParam (*p, "limGain", 6.0f);
            process (*p, *buffer, size);
        }
        float worst = 0.0f;
        for (int i = 0; i < a.getNumSamples(); ++i)
            worst = juce::jmax (worst, std::abs (a.getSample (0, i) - b.getSample (0, i)));
        std::cout << "  512 vs 64-sample buffers: difference " << juce::String (om::gainToDb (worst), 1) << " dB" << std::endl;
        check (worst < 1.0e-4f, "result does not depend on the buffer size");
    }
    {
        // ---- listening aids never reach the exported file
        juce::AudioBuffer<float> clean = makeSong (sr, 6.0), dirty (clean);
        for (auto* buffer : { &clean, &dirty })
        {
            auto p = makeProcessor (sr, block);
            p->applyPreset (2);
            setParam (*p, "limGain", 6.0f);
            p->setNonRealtime (true);
            if (buffer == &dirty) { setParam (*p, "lvlMatch", 1.0f); p->monitorDelta = true; p->monitorMono = true; p->monitorSide = true; p->monitorSoloHz = 1000.0f; }
            process (*p, *buffer, block);
        }
        float worst = 0.0f;
        for (int i = 0; i < clean.getNumSamples(); ++i)
            worst = juce::jmax (worst, std::abs (clean.getSample (0, i) - dirty.getSample (0, i)));
        check (worst == 0.0f, "Level Match, Delta, Mono, Side and frequency solo are ignored during export");
    }
    {
        // ---- listening aids: side only, and frequency solo
        double level[3] {};
        for (int k = 0; k < 3; ++k)
        {
            auto p = makeBare (sr, block);
            if (k == 0) p->monitorSide = true; else p->monitorSoloHz = 1000.0f;
            auto x = makeSine (sr, 48000, k == 2 ? 100.0 : 1000.0, 0.25f); // identical channels: no side signal
            process (*p, x, block);
            level[k] = rmsDb (x, 24000, 19200) - rmsDb (makeSine (sr, 48000, 1000.0, 0.25f), 24000, 19200);
        }
        std::cout << "  side of a mono signal " << juce::String (level[0], 0) << " dB; solo at 1 kHz: 1 kHz " << juce::String (level[1], 1)
                  << " dB, 100 Hz " << juce::String (level[2], 1) << " dB" << std::endl;
        check (level[0] < -120.0 && std::abs (level[1]) < 0.3 && level[2] < -40.0, "Side and frequency solo isolate what they should");
    }
    {
        // ---- widening leaves the bass alone
        double gain[2] {};
        for (int k = 0; k < 2; ++k)
        {
            auto p = makeBare (sr, block);
            setParam (*p, "stOn", 1.0f);
            setParam (*p, "stWidth", 180.0f);
            auto x = makeSine (sr, 48000, k == 0 ? 50.0 : 4000.0, 0.2f);
            x.applyGain (1, 0, x.getNumSamples(), -1.0f); // pure side
            const double before = rmsDb (x, 24000, 19200);
            process (*p, x, block);
            gain[k] = rmsDb (x, 24000, 19200) - before;
        }
        std::cout << "  width 180%: side at 50 Hz +" << juce::String (gain[0], 1) << " dB, at 4 kHz +" << juce::String (gain[1], 1) << " dB" << std::endl;
        check (gain[0] < 0.7 && gain[1] > 4.5, "widening keeps the low end in place");
    }
    {
        // ---- Air band: half the gain at its frequency, all of it an octave up, still rising; cuts mirror boosts
        double worst = 0.0, mirror = 0.0;
        bool rising = true;
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
            for (const double gain : { 0.5, 1.0, 3.0, 6.0 })
                for (const double hz : { 4000.0, 8000.0, 10000.0 })
                {
                    const auto f = om::eq::air (rate, hz, gain), c = om::eq::air (rate, hz, -gain);
                    worst = juce::jmax (worst, std::abs (f.magnitudeDb (hz, rate) - gain * 0.5));
                    if (2.0 * hz < 0.48 * rate) worst = juce::jmax (worst, std::abs (f.magnitudeDb (2.0 * hz, rate) - gain) / juce::jmax (1.0, gain / 3.0));
                    double last = -1.0;
                    for (double x = 100.0; x < 20000.0; x *= 1.1)
                    {
                        const double db = f.magnitudeDb (x, rate);
                        rising = rising && db > last;
                        last = db;
                        mirror = juce::jmax (mirror, std::abs (db + c.magnitudeDb (x, rate)));
                    }
                }
        std::cout << "  air band: worst deviation " << juce::String (worst, 2) << " dB" << std::endl;
        check (worst < 0.25 && mirror < 1.0e-6 && rising, "Air follows the Baxandall curve and keeps rising to 20 kHz");
    }
    {
        // ---- mono loss and mix checks
        auto run = [&] (std::function<void (juce::AudioBuffer<float>&)> change)
        {
            auto p = makeBare (sr, block);
            auto x = makeSong (sr, 6.0);
            change (x);
            process (*p, x, block);
            struct R { float low, mid, high, plr; int clips; };
            return R { p->meters.monoLoss[0].load(), p->meters.monoLoss[1].load(), p->meters.monoLoss[2].load(),
                       p->meters.mixPeak.load() - p->meters.mixIntegrated.load(), p->meters.mixClips.load() };
        };
        const auto clean = run ([] (auto&) {});
        const auto flipped = run ([] (auto& x) { x.applyGain (1, 0, x.getNumSamples(), -1.0f); });
        const auto clipped = run ([] (auto& x)
        {
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < x.getNumSamples(); ++i)
                    x.setSample (c, i, 0.5f * juce::jlimit (-1.0f, 1.0f, x.getSample (c, i) * 2.5f)); // clipped, then turned down
        });
        std::cout << "  mono loss low/mid/high: normal " << juce::String (clean.low, 1) << "/" << juce::String (clean.mid, 1) << "/" << juce::String (clean.high, 1)
                  << " dB, one channel inverted " << juce::String (flipped.low, 1) << "/" << juce::String (flipped.mid, 1) << " dB; flat tops: clean "
                  << clean.clips << ", clipped " << clipped.clips << std::endl;
        check (clean.low > -0.5f && clean.mid > -4.0f && flipped.low < -10.0f, "mono check finds cancelled bass");
        check (clean.clips == 0 && clipped.clips >= 5, "a clipped mix is recognised, even after it was turned down");
    }
    {
        // ---- reference track: 44.1 kHz file in a 48 kHz session
        const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("om-reference-test.wav");
        file.deleteFile();
        auto ref = makeSong (44100.0, 20.0, -6.0f);
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), 44100.0, 2, 24, {}, 0));
            writer->writeFromAudioSampleBuffer (ref, 0, ref.getNumSamples());
        }
        auto wait = [] (OpenMasterProcessor& p) { for (int i = 0; i < 600 && p.isReferenceLoading(); ++i) juce::Thread::sleep (50); };

        auto p = makeBare (sr, block);
        p->loadReference (file);
        wait (*p);
        const auto track = p->getReference();
        check (track != nullptr && juce::exactlyEqual (track->sampleRate, sr), "reference loads and is resampled to the session");
        if (track != nullptr)
        {
            om::LoudnessMeter direct;
            direct.prepare (44100.0);
            direct.process (ref.getArrayOfReadPointers(), 2, ref.getNumSamples());
            check (std::abs (track->lufs - direct.integrated) < 0.05f, "reference loudness is measured correctly");

            // heard at the loudness of the master
            const auto song = makeSong (sr, 12.0, -12.0f);
            auto x = song;
            process (*p, x, block);
            p->monitorReference = true;
            x = song;
            process (*p, x, block);
            om::LoudnessMeter heard, master;
            for (auto* m : { &heard, &master }) m->prepare (sr);
            heard.process (x.getArrayOfReadPointers(), 2, x.getNumSamples());
            master.process (song.getArrayOfReadPointers(), 2, song.getNumSamples());
            std::cout << "  reference " << juce::String (track->lufs, 1) << " LUFS, heard at " << juce::String (heard.integrated, 1)
                      << " next to a master at " << juce::String (master.integrated, 1) << std::endl;
            float difference = 0.0f;
            for (int i = 48000; i < 96000; ++i) difference = juce::jmax (difference, std::abs (x.getSample (0, i) - song.getSample (0, i)));
            check (std::abs (heard.integrated - master.integrated) < 0.5f && difference > 0.01f, "reference plays at the loudness of the master");

            // never exported
            p->setNonRealtime (true);
            p->prepareToPlay (sr, block);
            x = song;
            process (*p, x, block);
            const int lat = p->getLatencySamples();
            float worst = 0.0f;
            for (int i = 0; i < x.getNumSamples() - lat; ++i) worst = juce::jmax (worst, std::abs (x.getSample (0, i + lat) - song.getSample (0, i)));
            check (worst == 0.0f, "reference never reaches the exported file");
            p->setNonRealtime (false);

            // saved with the project, follows the sample rate
            juce::MemoryBlock state;
            p->getStateInformation (state);
            auto q = makeBare (96000.0, block);
            q->setStateInformation (state.getData(), (int) state.getSize());
            wait (*q);
            q->prepareToPlay (44100.0, block);
            wait (*q);
            check (q->getReference() != nullptr && juce::exactlyEqual (q->getReference()->sampleRate, 44100.0), "reference comes back with the project at any sample rate");
            q->loadReference (file.getSiblingFile ("missing.wav"));
            wait (*q);
            check (q->getReference() == nullptr && q->getReferenceError().isNotEmpty(), "a missing reference is reported, not fatal");
        }
        file.deleteFile();
    }
    {
        // ---- dither
        auto p = makeBare (sr, block);
        setParam (*p, "dither", 1.0f);
        juce::AudioBuffer<float> x (2, 96000);
        x.clear();
        process (*p, x, block);
        bool onGrid = true;
        for (int i = 0; i < x.getNumSamples(); ++i)
            onGrid = onGrid && std::abs (x.getSample (0, i) * 32768.0f - std::round (x.getSample (0, i) * 32768.0f)) < 1.0e-3f;
        const double noise = rmsDb (x, 0, 96000);
        std::cout << "  16-bit TPDF dither noise " << juce::String (noise, 1) << " dBFS RMS" << std::endl;
        check (onGrid && std::abs (noise + 96.3) < 0.5, "dither lands on the 16-bit grid at the theoretical noise level");
    }
    {
        // ---- undo / redo restores parameters and module order
        auto p = makeProcessor (sr, block);
        p->setParameterValue ("eqMidGain", 3.0f);  p->storeHistoryStep();
        p->moveModuleTo (om::ModSat, 0);           p->storeHistoryStep();
        const auto moved = p->getOrder();
        p->undo();
        const bool orderBack = p->getOrder() == om::defaultOrder() && std::abs (getParam (*p, "eqMidGain") - 3.0f) < 0.01f;
        p->undo();
        const bool gainBack = std::abs (getParam (*p, "eqMidGain")) < 0.01f && ! p->canUndo();
        p->redo();
        p->redo();
        check (orderBack && gainBack && p->getOrder() == moved && ! p->canRedo(), "undo and redo restore controls and module order");
    }

    //==========================================================================
    std::cout << "Versions, order and state" << std::endl;
    {
        auto p = makeProcessor (sr, block);
        p->applyPreset (0);
        const float original = getParam (*p, "compThresh");

        p->switchToSlot (1);
        check (p->getActiveSlot() == 1 && p->isSlotUsed (1), "switching to an empty version copies the chain");
        check (std::abs (getParam (*p, "compThresh") - original) < 1.0e-4f, "copied version has the same settings");

        setParam (*p, "compThresh", -30.0f);
        p->moveModule (om::ModSat, -3);
        const om::Order orderB = p->getOrder();
        check (om::isValidOrder (orderB) && orderB != om::defaultOrder(), "module can be moved");

        p->switchToSlot (0);
        check (std::abs (getParam (*p, "compThresh") - original) < 1.0e-3f, "version A keeps its own settings");
        check (p->getOrder() == om::defaultOrder(), "version A keeps its own order");

        p->switchToSlot (1);
        check (std::abs (getParam (*p, "compThresh") + 30.0f) < 1.0e-3f && p->getOrder() == orderB, "version B is restored");

        juce::MemoryBlock state;
        p->getStateInformation (state);

        auto q = makeProcessor (sr, block);
        q->setStateInformation (state.getData(), (int) state.getSize());
        check (q->getActiveSlot() == 1, "state restores active version");
        check (std::abs (getParam (*q, "compThresh") + 30.0f) < 1.0e-3f, "state restores parameters");
        check (q->getOrder() == orderB, "state restores module order");
        q->switchToSlot (0);
        check (std::abs (getParam (*q, "compThresh") - original) < 1.0e-3f, "state restores other versions");

        auto chain = p->captureChain();
        q->applyChain (juce::ValueTree::fromXml (*chain.createXml()));
        check (std::abs (getParam (*q, "compThresh") + 30.0f) < 1.0e-3f, "chain file round-trip");
    }

    //==========================================================================
    if (snapshotPath.isNotEmpty())
    {
        std::cout << "Editor snapshots" << std::endl;
        auto p = makeProcessor (sr, block);
        p->applyPreset (9);
        p->startLearn();
        const auto song = makeSong (sr, 12.0, -3.0f);
        for (int pass = 0; pass < 6 && p->getLearnState() == OpenMasterProcessor::LearnState::listening; ++pass)
        {
            juce::AudioBuffer<float> audio (song);
            juce::MidiBuffer midi;
            for (int start = 0; start < audio.getNumSamples(); start += block)
            {
                juce::AudioBuffer<float> b (audio.getArrayOfWritePointers(), 2, start, juce::jmin (block, audio.getNumSamples() - start));
                p->processBlock (b, midi);
                p->learnTick();
            }
        }
        std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
        auto* ed = dynamic_cast<OpenMasterEditor*> (editor.get());
        juce::AudioBuffer<float> audio (song);
        process (*p, audio, block);

        std::function<void (juce::Component&, const juce::String&)> press = [&] (juce::Component& c, const juce::String& label)
        {
            if (auto* b = dynamic_cast<juce::TextButton*> (&c))
                if (b->getButtonText() == label && b->onClick) b->onClick();
            for (auto* child : c.getChildren()) press (*child, label);
        };
        auto write = [&] (const juce::String& path)
        {
            for (int i = 0; i < 12; ++i) ed->refresh();
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.6667f);
            juce::File out (path);
            out.deleteFile();
            juce::FileOutputStream stream (out);
            juce::PNGImageFormat png;
            check (stream.openedOk() && png.writeImageToStream (image, stream), "wrote " + out.getFullPathName());
        };
        write (snapshotPath);
        {
            // a brighter song as the reference
            const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Reference song.wav");
            file.deleteFile();
            auto ref = makeSong (sr, 20.0, -1.0f);
            for (int c = 0; c < 2; ++c)
            {
                auto f = om::eq::highShelf (sr, 5000.0, 4.0);
                for (int i = 0; i < ref.getNumSamples(); ++i) ref.setSample (c, i, 0.6f * (float) f.process (ref.getSample (c, i)));
            }
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (new juce::FileOutputStream (file), sr, 2, 24, {}, 0));
                writer->writeFromAudioSampleBuffer (ref, 0, ref.getNumSamples());
            }
            p->loadReference (file);
            for (int i = 0; i < 600 && p->isReferenceLoading(); ++i) juce::Thread::sleep (50);
            for (int k = 0; k < 120; ++k)
            {
                juce::AudioBuffer<float> part (2, 4096);
                for (int c = 0; c < 2; ++c) part.copyFrom (c, 0, song, c, 48000 + k * 4096, 4096);
                process (*p, part, block);
                ed->refresh();
            }
            setParam (*p, "eqHighType", 1.0f);
            write (snapshotPath.replace (".png", "-reference.png"));
            file.deleteFile();
        }
        press (*editor, "DYNAMICS");
        ed->selectModule (om::ModLimit);
        write (snapshotPath.replace (".png", "-dynamics.png"));
    }

    std::cout << std::endl << (failures == 0 ? "ALL TESTS PASSED" : juce::String (failures) + " TEST(S) FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
