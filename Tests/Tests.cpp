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
        const bool atLimit = getParam (*p, "limGain") >= 17.9f;
        if (atLimit)
            std::cout << "  note: " << p->getLearnMessage() << std::endl;
        check (std::abs (lufs - target) <= 1.0f || (atLimit && p->getLearnMessage().contains ("limit")),
               "  within 1 LU of the target (or reports the limiter limit)");
        check (tp <= ceilingDb + 0.3f, "  true peak within 0.3 dB of the ceiling");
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
        std::cout << "Editor snapshot" << std::endl;
        auto p = makeProcessor (sr, block);
        p->applyPreset (5);
        juce::AudioBuffer<float> audio (mix);
        process (*p, audio, block);
        p->switchToSlot (1);
        setParam (*p, "limGain", 3.0f);
        setParam (*p, "clipOn", 0.0f);
        juce::AudioBuffer<float> audio2 (mix);

        std::unique_ptr<juce::AudioProcessorEditor> editor (p->createEditor());
        auto* ed = dynamic_cast<OpenMasterEditor*> (editor.get());
        ed->refresh();
        p->switchToSlot (0);
        process (*p, audio2, block);
        ed->refresh();
        p->switchToSlot (1);
        juce::AudioBuffer<float> audio3 (mix);
        process (*p, audio3, block);
        ed->refresh();

        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 1.6667f);
        juce::File out (snapshotPath);
        out.deleteFile();
        juce::FileOutputStream stream (out);
        juce::PNGImageFormat png;
        check (stream.openedOk() && png.writeImageToStream (image, stream), "wrote " + out.getFullPathName());
    }

    std::cout << std::endl << (failures == 0 ? "ALL TESTS PASSED" : juce::String (failures) + " TEST(S) FAILED") << std::endl;
    return failures == 0 ? 0 : 1;
}
