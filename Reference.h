#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "DSP.h"

namespace om
{
/** A commercial track to compare the master with: measured completely, but only its loudest
    minute is kept in memory for listening. Immutable once loaded. */
struct ReferenceTrack
{
    juce::String path, name;
    double sampleRate = 0.0;            // of `audio`
    juce::AudioBuffer<float> audio;     // loudest minute, resampled to the session
    float lufs = -100.0f, truePeakDb = -100.0f, plr = 0.0f, lra = 0.0f;
    std::array<float, BandSpectrum::numPoints> spectrumDb {}; // average spectrum, same scale as the analyser

    /** Reads and measures a file. Slow: call it from a background thread. Returns nullptr and an error text on failure. */
    static std::shared_ptr<const ReferenceTrack> load (const juce::File& file, double targetRate,
                                                       const std::atomic<bool>& abort, juce::String& error)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->numChannels < 1 || reader->sampleRate < 8000.0)
        {
            error = file.existsAsFile() ? "This file format cannot be read. Use WAV, AIFF, FLAC or MP3." : "The reference file was not found.";
            return nullptr;
        }

        constexpr int block = 4096;
        const double rate = reader->sampleRate;
        const auto total = juce::jmin (reader->lengthInSamples, (juce::int64) (rate * 1200.0));
        if (total < (juce::int64) (rate * 5.0))
        {
            error = "The reference is too short: at least 5 seconds are needed.";
            return nullptr;
        }

        auto result = std::make_shared<ReferenceTrack>();
        result->path = file.getFullPathName();
        result->name = file.getFileNameWithoutExtension();

        LoudnessMeter meter;
        meter.prepare (rate);
        TruePeakMeter peak;
        peak.prepare (block);
        BandSpectrum bands;
        std::vector<float> frame, power ((size_t) BandSpectrum::numPoints);
        std::vector<double> sum ((size_t) BandSpectrum::numPoints, 0.0), energyPerBlock;
        juce::AudioBuffer<float> buffer (2, block);

        for (juce::int64 pos = 0; pos < total; pos += block)
        {
            if (abort.load())
                return nullptr;
            const int n = (int) juce::jmin ((juce::int64) block, total - pos);
            buffer.clear();
            reader->read (&buffer, 0, n, pos, true, true);
            if (reader->numChannels == 1)
                buffer.copyFrom (1, 0, buffer, 0, 0, n);

            meter.process (buffer.getArrayOfReadPointers(), 2, n);
            peak.process (buffer.getArrayOfReadPointers(), 2, n);

            double energy = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const float l = buffer.getSample (0, i), r = buffer.getSample (1, i);
                frame.push_back (0.5f * (l + r));
                energy += (double) l * l + (double) r * r;
            }
            energyPerBlock.push_back (energy);

            if ((int) frame.size() >= BandSpectrum::fftSize)
            {
                if (bands.analyse (frame.data(), rate, power.data()) > 1.0e-6)
                    for (size_t p = 0; p < sum.size(); ++p)
                        sum[p] += power[p];
                frame.clear();
            }
        }

        result->lufs = meter.integrated;
        result->lra = meter.loudnessRange;
        result->truePeakDb = gainToDb (peak.maxPeak);
        result->plr = result->truePeakDb - result->lufs;
        if (result->lufs < -60.0f)
        {
            error = "The reference is silent.";
            return nullptr;
        }

        double all = 0.0;
        for (double s : sum) all += s;
        for (size_t p = 0; p < sum.size(); ++p)
            result->spectrumDb[p] = (float) (10.0 * std::log10 (sum[p] / juce::jmax (1.0e-20, all) + 1.0e-12));

        // the loudest minute
        const int window = juce::jmin ((int) energyPerBlock.size(), (int) (60.0 * rate / block));
        double running = std::accumulate (energyPerBlock.begin(), energyPerBlock.begin() + window, 0.0), best = running;
        int bestStart = 0;
        for (int i = window; i < (int) energyPerBlock.size(); ++i)
        {
            running += energyPerBlock[(size_t) i] - energyPerBlock[(size_t) (i - window)];
            if (running > best) { best = running; bestStart = i - window + 1; }
        }

        const auto start = (juce::int64) bestStart * block;
        const int length = (int) juce::jmin ((juce::int64) window * block, total - start);
        constexpr int padding = 256; // the resampler reads a little past the end
        juce::AudioBuffer<float> source (2, length + padding);
        source.clear();
        reader->read (&source, 0, length, start, true, true);
        if (reader->numChannels == 1)
            source.copyFrom (1, 0, source, 0, 0, length);

        const double ratio = rate / targetRate;
        const int outLength = (int) (length / ratio);
        result->audio.setSize (2, outLength);
        for (int c = 0; c < 2; ++c)
        {
            if (std::abs (ratio - 1.0) < 1.0e-9)
                result->audio.copyFrom (c, 0, source, c, 0, outLength);
            else
            {
                juce::WindowedSincInterpolator resampler;
                resampler.process (ratio, source.getReadPointer (c), result->audio.getWritePointer (c), outLength);
            }
        }
        const int fade = juce::jmin (outLength / 4, (int) (targetRate * 0.02));
        result->audio.applyGainRamp (0, fade, 0.0f, 1.0f);   // clean loop point
        result->audio.applyGainRamp (outLength - fade, fade, 1.0f, 0.0f);
        result->sampleRate = targetRate;
        return result;
    }
};

} // namespace om
