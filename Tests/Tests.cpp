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
        for (int lag = 0; lag < 400; ++lag)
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
