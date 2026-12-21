#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace om
{

inline float dbToGain (float db) noexcept { return std::exp (db * 0.11512925465f); }
inline float gainToDb (float g) noexcept  { return g > 1.0e-6f ? 20.0f * std::log10 (g) : -120.0f; }

//==============================================================================
/** Feed-forward gain computer with a soft knee and a two-stage (program-dependent) release.

    The fast stage follows the music with the user's attack/release. A slow stage follows the
    fast one with a long time constant and holds the average reduction, so sustained loud
    passages are levelled smoothly instead of being pumped by every kick (the idea behind
    "auto release" on mastering bus compressors). Returns gain reduction in dB (<= 0). */
class GainComputer
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { fastDb = 0.0f; slowDb = 0.0f; }

    void setTimes (float attackMs, float releaseMs)
    {
        auto coef = [this] (double ms) { return (float) std::exp (-1.0 / (juce::jmax (0.05, ms) * 0.001 * sr)); };
        attackCoef      = coef (attackMs);
        releaseCoef     = coef (juce::jmax (1.0f, releaseMs));
        slowAttackCoef  = coef (juce::jmax (150.0f, releaseMs * 1.5f));
        slowReleaseCoef = coef (juce::jmax (600.0f, releaseMs * 4.0f));
    }

    float process (float levelLin, float thresholdDb, float ratio, float kneeDb = 6.0f) noexcept
    {
        const float inDb  = gainToDb (levelLin);
        const float over  = inDb - thresholdDb;
        const float slope = 1.0f / juce::jmax (1.0f, ratio) - 1.0f;
        float target = 0.0f;

        if (2.0f * over <= -kneeDb)
            target = 0.0f;
        else if (2.0f * std::abs (over) < kneeDb)
            target = slope * (over + 0.5f * kneeDb) * (over + 0.5f * kneeDb) / (2.0f * kneeDb);
        else
            target = slope * over;

        const float coef = target < fastDb ? attackCoef : releaseCoef;
        fastDb = coef * fastDb + (1.0f - coef) * target;

        const float slowCoef = fastDb < slowDb ? slowAttackCoef : slowReleaseCoef;
        slowDb = slowCoef * slowDb + (1.0f - slowCoef) * fastDb;

        return juce::jmin (fastDb, slowDb);
    }

private:
    double sr = 44100.0;
    float attackCoef = 0.0f, releaseCoef = 0.0f, slowAttackCoef = 0.0f, slowReleaseCoef = 0.0f;
    float fastDb = 0.0f, slowDb = 0.0f;
};

/** Mean-square level detector (stereo-linked RMS) with a time constant in milliseconds. */
class RmsDetector
{
public:
    void prepare (double sr, float timeMs) { coef = (float) std::exp (-1.0 / (timeMs * 0.001 * sr)); ms = 0.0f; }
    void reset() { ms = 0.0f; }
    float process (float squaredInput) noexcept
    {
        ms = coef * ms + (1.0f - coef) * squaredInput;
        return std::sqrt (ms);
    }
private:
    float coef = 0.99f, ms = 0.0f;
};

/** First-order shelving filter (6 dB/oct), designed with the bilinear transform. */
class FirstOrderShelf
{
public:
    enum class Type { low, high };

    void setup (double sr, Type type, float cornerHz, float gainDb)
    {
        const double g = std::pow (10.0, gainDb / 20.0);
        const double wc = juce::MathConstants<double>::twoPi * cornerHz;
        const double k = wc / std::tan (wc / (2.0 * sr)); // pre-warped bilinear constant
        // analogue prototypes: low shelf (s + g wc) / (s + wc), high shelf (g s + wc) / (s + wc)
        const double bs = type == Type::low ? 1.0 : g, b0 = type == Type::low ? g * wc : wc;
        const double as = 1.0, a0 = wc;
        const double norm = as * k + a0;
        b0z = (float) ((bs * k + b0) / norm);
        b1z = (float) ((b0 - bs * k) / norm);
        a1z = (float) ((a0 - as * k) / norm);
    }

    void reset() { z = 0.0f; }

    float process (float x) noexcept
    {
        const float y = b0z * x + z;
        z = b1z * x - a1z * y;
        return y;
    }

private:
    float b0z = 1.0f, b1z = 0.0f, a1z = 0.0f, z = 0.0f;
};

/** Sliding maximum over the last N samples (monotonic deque, O(1) per sample). */
class SlidingMax
{
public:
    void prepare (int windowLength)
    {
        length = juce::jmax (1, windowLength);
        values.assign ((size_t) length + 1, 0.0f);
        indices.assign ((size_t) length + 1, 0);
        reset();
    }

    void reset() noexcept { head = tail = 0; index = 0; }

    float process (float v) noexcept
    {
        const int cap = length + 1;
        while (head != tail && values[(size_t) ((tail - 1 + cap) % cap)] <= v)
            tail = (tail - 1 + cap) % cap;
        values[(size_t) tail] = v;
        indices[(size_t) tail] = index;
        tail = (tail + 1) % cap;
        while (indices[(size_t) head] <= index - length)
            head = (head + 1) % cap;
        ++index;
        return values[(size_t) head];
    }

private:
    int length = 1, head = 0, tail = 0;
    juce::int64 index = 0;
    std::vector<float> values;
    std::vector<juce::int64> indices;
};

/** Simple integer delay line per channel. */
class DelayLine
{
public:
    void prepare (int maxChannels, int delaySamples)
    {
        length = juce::jmax (1, delaySamples);
        buffers.assign ((size_t) maxChannels, std::vector<float> ((size_t) length, 0.0f));
        pos = 0;
    }
    void reset() { for (auto& b : buffers) std::fill (b.begin(), b.end(), 0.0f); pos = 0; }
    int getDelay() const noexcept { return length; }

    /** Pushes one frame and returns the frame from `length` samples ago (in place). */
    void process (float* frame, int numCh) noexcept
    {
        for (int c = 0; c < numCh; ++c)
        {
            auto& b = buffers[(size_t) c];
            const float out = b[(size_t) pos];
            b[(size_t) pos] = frame[c];
            frame[c] = out;
        }
        if (++pos >= length) pos = 0;
    }

private:
    std::vector<std::vector<float>> buffers;
    int length = 1, pos = 0;
};

//==============================================================================
class DcBlocker
{
public:
    void prepare (double sr) { r = (float) (1.0 - juce::MathConstants<double>::twoPi * 8.0 / sr); reset(); }
    void reset() { x1 = y1 = 0.0f; }

    float process (float x) noexcept
    {
        const float y = x - x1 + r * y1;
        x1 = x;
        y1 = y;
        return y;
    }

private:
    float r = 0.999f, x1 = 0.0f, y1 = 0.0f;
};

//==============================================================================
/** Two-stage look-ahead true-peak limiter.

    Detection: peaks are measured on a 4x windowed-sinc interpolation of the input, so
    inter-sample peaks are caught. The required gain reduction (dB) goes through a sliding
    maximum over the 5 ms look-ahead window, then two stages:
      - fast stage: instant attack, release set by the user (catches transients),
      - slow stage: follows the fast stage with a long attack/release and holds the average
        reduction, so dense passages are levelled instead of pumped.
    The larger of the two is converted to gain and smoothed by two cascaded moving averages
    spanning the look-ahead window (an S-shaped, low-distortion attack). Because every gain
    value inside the window is at or below the gain the delayed sample needs, the output can
    never exceed the ceiling. */
class LookaheadLimiter
{
public:
    void prepare (double sampleRate, int maxChannels)
    {
        sr = sampleRate;
        length = juce::jmax (8, (int) std::round (0.005 * sr));
        box1Len = length / 2;
        box2Len = length - box1Len;
        box1.assign ((size_t) box1Len, 1.0);
        box2.assign ((size_t) box2Len, 1.0);
        dequeValue.assign ((size_t) length + 1, 0.0f);
        dequeIndex.assign ((size_t) length + 1, 0);
        delay.assign ((size_t) maxChannels, std::vector<float> ((size_t) (length - 1 + detectDelay), 0.0f));
        history.assign ((size_t) maxChannels, {});

        for (int k = 1; k < 4; ++k)
        {
            float sum = 0.0f;
            for (int i = 0; i < taps; ++i)
            {
                const double u = k / 4.0 - (i - (detectDelay - 1));
                const double sinc = std::abs (u) < 1.0e-9 ? 1.0 : std::sin (juce::MathConstants<double>::pi * u) / (juce::MathConstants<double>::pi * u);
                const double window = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * u / (detectDelay + 0.5));
                interp[(size_t) k - 1][(size_t) i] = (float) (sinc * window);
                sum += interp[(size_t) k - 1][(size_t) i];
            }
            for (auto& c : interp[(size_t) k - 1])
                c /= sum;
        }
        reset();
    }

    void reset()
    {
        std::fill (box1.begin(), box1.end(), 1.0);
        std::fill (box2.begin(), box2.end(), 1.0);
        for (auto& d : delay) std::fill (d.begin(), d.end(), 0.0f);
        for (auto& h : history) h.fill (0.0f);
        box1Sum = (double) box1Len;
        box2Sum = (double) box2Len;
        b1Pos = b2Pos = delayPos = 0;
        dqHead = dqTail = 0;
        sampleIndex = 0;
        fastDb = slowDb = 0.0f;
        minGain = 1.0f;
    }

    int getLatency() const noexcept { return length - 1 + detectDelay; }

    void setParameters (float ceilingDb, float releaseMs, float driveDb = 0.0f)
    {
        ceiling = dbToGain (ceilingDb);
        // the interpolator under-reads slightly under very heavy limiting; keep a small margin
        const float margin = juce::jlimit (0.05f, 0.3f, 0.05f + 0.015f * driveDb);
        detectCeilingDb = ceilingDb - margin;
        auto coef = [this] (double ms) { return (float) std::exp (-1.0 / (ms * 0.001 * sr)); };
        fastRelease = coef (juce::jmax (5.0f, releaseMs));
        slowAttack  = coef (juce::jmax (80.0f, releaseMs * 2.0f));
        slowRelease = coef (juce::jmax (500.0f, releaseMs * 6.0f));
    }

    void process (float* const* ch, int numCh, int n, bool enabled, float inputGain) noexcept
    {
        const float drive = enabled ? inputGain : 1.0f;
        const int delayLen = length - 1 + detectDelay;

        for (int i = 0; i < n; ++i)
        {
            // --- true-peak detection on the incoming (not yet delayed) signal
            float peak = 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                ch[c][i] *= drive;
                auto& h = history[(size_t) c];
                std::copy (h.begin() + 1, h.end(), h.begin());
                h[(size_t) taps - 1] = ch[c][i];

                peak = juce::jmax (peak, std::abs (h[(size_t) detectDelay - 1]));
                for (const auto& coefs : interp)
                {
                    float v = 0.0f;
                    for (int t = 0; t < taps; ++t)
                        v += h[(size_t) t] * coefs[(size_t) t];
                    peak = juce::jmax (peak, std::abs (v));
                }
            }

            const float reqDb = enabled ? juce::jmax (0.0f, gainToDb (peak) - detectCeilingDb) : 0.0f;

            // --- sliding maximum over the look-ahead window (monotonic deque, O(1))
            const int cap = length + 1;
            while (dqHead != dqTail && dequeValue[(size_t) ((dqTail - 1 + cap) % cap)] <= reqDb)
                dqTail = (dqTail - 1 + cap) % cap;
            dequeValue[(size_t) dqTail] = reqDb;
            dequeIndex[(size_t) dqTail] = sampleIndex;
            dqTail = (dqTail + 1) % cap;
            while (dequeIndex[(size_t) dqHead] <= sampleIndex - length)
                dqHead = (dqHead + 1) % cap;
            const float maxDb = dequeValue[(size_t) dqHead];
            ++sampleIndex;

            // --- fast stage (peaks) and slow stage (levelling)
            // The slow stage is the running average of the required reduction. The fast stage
            // releases only down to that floor: on dense material the gain barely moves (no
            // pumping), on sparse peaks the floor is near 0 dB and the limiter recovers fully.
            const float sc = maxDb > slowDb ? slowAttack : slowRelease;
            slowDb = sc * slowDb + (1.0f - sc) * maxDb;
            const float floorDb = juce::jmax (maxDb, slowDb);
            fastDb = maxDb >= fastDb ? maxDb : floorDb + (fastDb - floorDb) * fastRelease;
            const double g = (double) dbToGain (-juce::jmax (fastDb, floorDb));

            // --- two cascaded moving averages (S-shaped attack across the window)
            box1Sum += g - box1[(size_t) b1Pos];
            box1[(size_t) b1Pos] = g;
            if (++b1Pos >= box1Len) { b1Pos = 0; box1Sum = 0.0; for (double v : box1) box1Sum += v; }
            const double g1 = box1Sum / (double) box1Len;

            box2Sum += g1 - box2[(size_t) b2Pos];
            box2[(size_t) b2Pos] = g1;
            if (++b2Pos >= box2Len) { b2Pos = 0; box2Sum = 0.0; for (double v : box2) box2Sum += v; }
            const float gain = (float) (box2Sum / (double) box2Len);
            minGain = juce::jmin (minGain, gain);

            // --- apply to the delayed signal
            for (int c = 0; c < numCh; ++c)
            {
                auto& d = delay[(size_t) c];
                const float delayed = d[(size_t) delayPos];
                d[(size_t) delayPos] = ch[c][i];
                float y = delayed * gain;
                if (enabled)
                    y = juce::jlimit (-ceiling, ceiling, y);
                ch[c][i] = y;
            }
            if (++delayPos >= delayLen)
                delayPos = 0;
        }
    }

    float getAndResetMinGain() noexcept
    {
        const float g = minGain;
        minGain = 1.0f;
        return g;
    }

private:
    static constexpr int taps = 24, detectDelay = taps / 2;

    double sr = 44100.0;
    int length = 240, box1Len = 120, box2Len = 120, b1Pos = 0, b2Pos = 0, delayPos = 0;
    int dqHead = 0, dqTail = 0;
    juce::int64 sampleIndex = 0;
    float ceiling = 1.0f, detectCeilingDb = 0.0f;
    float fastRelease = 0.999f, slowAttack = 0.999f, slowRelease = 0.9999f;
    float fastDb = 0.0f, slowDb = 0.0f, minGain = 1.0f;
    double box1Sum = 0.0, box2Sum = 0.0;
    std::vector<double> box1, box2;
    std::vector<float> dequeValue;
    std::vector<juce::int64> dequeIndex;
    std::vector<std::vector<float>> delay;
    std::vector<std::array<float, taps>> history;
    std::array<std::array<float, taps>, 3> interp {};
};

//==============================================================================
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    double process (double x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void reset() noexcept { z1 = z2 = 0.0; }
};

/** ITU-R BS.1770 / EBU R128 loudness: momentary (400 ms), short-term (3 s)
    and gated integrated loudness (histogram with 0.1 LU resolution). */
class LoudnessMeter
{
public:
    void prepare (double sr)
    {
        // K-weighting stage 1: high shelf
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K  = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double Vh = std::pow (10.0, G / 20.0);
            const double Vb = std::pow (Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            for (auto& f : shelf)
            {
                f.b0 = (Vh + Vb * K / Q + K * K) / a0;
                f.b1 = 2.0 * (K * K - Vh) / a0;
                f.b2 = (Vh - Vb * K / Q + K * K) / a0;
                f.a1 = 2.0 * (K * K - 1.0) / a0;
                f.a2 = (1.0 - K / Q + K * K) / a0;
            }
        }
        // K-weighting stage 2: high pass
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K  = std::tan (juce::MathConstants<double>::pi * f0 / sr);
            const double a0 = 1.0 + K / Q + K * K;
            for (auto& f : highpass)
            {
                f.b0 = 1.0; f.b1 = -2.0; f.b2 = 1.0;
                f.a1 = 2.0 * (K * K - 1.0) / a0;
                f.a2 = (1.0 - K / Q + K * K) / a0;
            }
        }

        blockLength = juce::jmax (1, (int) std::round (sr * 0.1));
        reset();
    }

    void reset()
    {
        for (auto& f : shelf) f.reset();
        for (auto& f : highpass) f.reset();
        blockAcc = 0.0;
        blockPos = 0;
        ring.fill (0.0);
        ringPos = 0;
        filled = 0;
        histEnergy.fill (0.0);
        histCount.fill (0);
        stHistEnergy.fill (0.0);
        stHistCount.fill (0);
        momentary = shortTerm = integrated = -100.0f;
        loudnessRange = 0.0f;
    }

    void process (const float* const* ch, int numCh, int n) noexcept
    {
        const int chans = juce::jmin (2, numCh);
        for (int i = 0; i < n; ++i)
        {
            double sum = 0.0;
            for (int c = 0; c < chans; ++c)
            {
                const double y = highpass[(size_t) c].process (shelf[(size_t) c].process ((double) ch[c][i]));
                sum += y * y;
            }
            blockAcc += sum;
            if (++blockPos >= blockLength)
                finishBlock();
        }
    }

    float momentary = -100.0f, shortTerm = -100.0f, integrated = -100.0f;
    float loudnessRange = 0.0f; // EBU Tech 3342 LRA, LU

private:
    static constexpr int ringSize = 30, histBins = 800;

    static float toLufs (double energy) noexcept
    {
        return energy > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (energy)) : -100.0f;
    }

    void finishBlock() noexcept
    {
        ring[(size_t) ringPos] = blockAcc / (double) blockLength;
        ringPos = (ringPos + 1) % ringSize;
        filled = juce::jmin (filled + 1, ringSize);
        blockAcc = 0.0;
        blockPos = 0;

        auto meanOfLast = [this] (int count)
        {
            double s = 0.0;
            for (int k = 1; k <= count; ++k)
                s += ring[(size_t) ((ringPos - k + ringSize) % ringSize)];
            return s / (double) count;
        };

        if (filled >= 4)
        {
            const double e = meanOfLast (4);
            momentary = toLufs (e);
            if (momentary >= -70.0f)
            {
                const int bin = juce::jlimit (0, histBins - 1, (int) ((momentary + 70.0f) * 10.0f));
                histEnergy[(size_t) bin] += e;
                histCount[(size_t) bin] += 1;
            }
            const double stEnergy = meanOfLast (filled);
            shortTerm = toLufs (stEnergy);
            integrated = computeIntegrated();

            if (filled >= ringSize && shortTerm >= -70.0f)
            {
                const int bin = juce::jlimit (0, histBins - 1, (int) ((shortTerm + 70.0f) * 10.0f));
                stHistEnergy[(size_t) bin] += stEnergy;
                stHistCount[(size_t) bin] += 1;
                loudnessRange = computeLra();
            }
        }
    }

    float computeIntegrated() const noexcept
    {
        double e = 0.0;
        uint64_t count = 0;
        for (int b = 0; b < histBins; ++b)
        {
            e += histEnergy[(size_t) b];
            count += histCount[(size_t) b];
        }
        if (count == 0)
            return -100.0f;

        const float relGate = toLufs (e / (double) count) - 10.0f;
        const int start = juce::jlimit (0, histBins - 1, (int) std::ceil ((relGate + 70.0f) * 10.0f));

        double e2 = 0.0;
        uint64_t count2 = 0;
        for (int b = start; b < histBins; ++b)
        {
            e2 += histEnergy[(size_t) b];
            count2 += histCount[(size_t) b];
        }
        return count2 > 0 ? toLufs (e2 / (double) count2) : -100.0f;
    }

    float computeLra() const noexcept
    {
        double e = 0.0;
        uint64_t count = 0;
        for (int b = 0; b < histBins; ++b)
        {
            e += stHistEnergy[(size_t) b];
            count += stHistCount[(size_t) b];
        }
        if (count < 10)
            return 0.0f;

        const float relGate = toLufs (e / (double) count) - 20.0f;
        const int start = juce::jlimit (0, histBins - 1, (int) std::ceil ((relGate + 70.0f) * 10.0f));

        uint64_t gated = 0;
        for (int b = start; b < histBins; ++b)
            gated += stHistCount[(size_t) b];
        if (gated < 2)
            return 0.0f;

        auto percentile = [&] (double p)
        {
            const auto wanted = (uint64_t) std::ceil (p * (double) gated);
            uint64_t acc = 0;
            for (int b = start; b < histBins; ++b)
            {
                acc += stHistCount[(size_t) b];
                if (acc >= wanted)
                    return -70.0f + ((float) b + 0.5f) * 0.1f;
            }
            return -70.0f + (float) histBins * 0.1f;
        };

        return juce::jmax (0.0f, percentile (0.95) - percentile (0.10));
    }

    std::array<Biquad, 2> shelf, highpass;
    int blockLength = 4800, blockPos = 0, ringPos = 0, filled = 0;
    double blockAcc = 0.0;
    std::array<double, ringSize> ring {};
    std::array<double, histBins> histEnergy {};
    std::array<uint64_t, histBins> histCount {};
    std::array<double, histBins> stHistEnergy {};
    std::array<uint64_t, histBins> stHistCount {};
};

//==============================================================================
/** 4x oversampled true-peak meter (ITU-R BS.1770 style approximation). */
class TruePeakMeter
{
public:
    void prepare (int maxBlock)
    {
        os = std::make_unique<juce::dsp::Oversampling<float>> (
            2, 2, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, false);
        os->initProcessing ((size_t) maxBlock);
        reset();
    }

    void reset()
    {
        if (os != nullptr)
            os->reset();
        maxPeak = 0.0f;
    }

    void process (const float* const* ch, int numCh, int n)
    {
        juce::dsp::AudioBlock<const float> block (ch, (size_t) numCh, (size_t) n);
        auto up = os->processSamplesUp (block);
        for (size_t c = 0; c < up.getNumChannels(); ++c)
        {
            const float* d = up.getChannelPointer (c);
            for (size_t i = 0; i < up.getNumSamples(); ++i)
                maxPeak = juce::jmax (maxPeak, std::abs (d[i]));
        }
        // sample peaks as a floor, in case the interpolator undershoots
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
                maxPeak = juce::jmax (maxPeak, std::abs (ch[c][i]));
    }

    float maxPeak = 0.0f;

private:
    std::unique_ptr<juce::dsp::Oversampling<float>> os;
};

//==============================================================================
/** Downward expander / gate with hold. Returns a linear gain per sample. */
class Expander
{
public:
    void prepare (double sampleRate) { sr = sampleRate; reset(); }
    void reset() { env = 0.0f; gainDb = 0.0f; holdCounter = 0; }

    void setParameters (float thresholdDb, float rangeDb, float ratio, float attackMs, float holdMs, float releaseMs)
    {
        threshold = thresholdDb;
        range = juce::jmax (0.0f, rangeDb);
        slope = juce::jmax (1.0f, ratio) - 1.0f;
        attackCoef  = (float) std::exp (-1.0 / (juce::jmax (0.05, (double) attackMs)  * 0.001 * sr));
        releaseCoef = (float) std::exp (-1.0 / (juce::jmax (1.0,  (double) releaseMs) * 0.001 * sr));
        detectorCoef = (float) std::exp (-1.0 / (0.03 * sr));
        holdSamples = (int) (holdMs * 0.001 * sr);
    }

    float process (float levelLin) noexcept
    {
        env = juce::jmax (levelLin, env * detectorCoef);
        const float below = threshold - gainToDb (env);
        const float target = below > 0.0f ? -juce::jmin (range, below * slope) : 0.0f;

        if (target >= gainDb)
        {
            gainDb = attackCoef * gainDb + (1.0f - attackCoef) * target;
            if (target > -0.01f)
                holdCounter = holdSamples;
        }
        else if (holdCounter > 0)
        {
            --holdCounter;
        }
        else
        {
            gainDb = releaseCoef * gainDb + (1.0f - releaseCoef) * target;
        }
        return dbToGain (gainDb);
    }

    float getReductionDb() const noexcept { return gainDb; }

private:
    double sr = 44100.0;
    float threshold = -60.0f, range = 12.0f, slope = 1.0f;
    float attackCoef = 0.0f, releaseCoef = 0.0f, detectorCoef = 0.0f;
    float env = 0.0f, gainDb = 0.0f;
    int holdSamples = 0, holdCounter = 0;
};

//==============================================================================
/** Transient shaper with look-ahead (SPL-style differential envelopes).

    A fast and a slow envelope follow the level; where the fast one rises above the slow one
    there is a transient. The gain is applied to the signal delayed by 2 ms, so the boost
    starts with the attack instead of after it, and it is smoothed so the sustain is not
    modulated. Positive amounts emphasise attacks, negative amounts soften them. */
class TransientShaper
{
public:
    void prepare (double sr, int maxChannels)
    {
        auto coef = [sr] (double ms) { return (float) std::exp (-1.0 / (ms * 0.001 * sr)); };
        // Both followers share the release, so in a steady sustain they read the same level
        // and the shaper does nothing; they only disagree while the level is rising.
        fastAtt = coef (0.5);  slowAtt = coef (25.0);
        release = coef (60.0);
        gainAtt = coef (1.0);  gainRel = coef (45.0);
        // 12 ms peak hold removes the waveform ripple down to ~40 Hz, so bass is not "detected" as attacks
        hold.prepare ((int) std::round (0.012 * sr));
        delay.prepare (maxChannels, (int) std::round (0.002 * sr));
        reset();
    }

    void reset() { fast = slow = 0.0f; gainDb = 0.0f; delay.reset(); hold.reset(); }
    int getLatency() const noexcept { return delay.getDelay(); }

    /** amount: -1..1. Always runs, so the latency stays constant. */
    void process (float* const* ch, int numCh, int n, float amount) noexcept
    {
        float frame[2] {};
        const bool active = std::abs (amount) > 1.0e-3f;
        for (int i = 0; i < n; ++i)
        {
            float level = 0.0f;
            for (int c = 0; c < numCh; ++c)
                level = juce::jmax (level, std::abs (ch[c][i]));
            level = hold.process (level);

            fast = level > fast ? fastAtt * fast + (1.0f - fastAtt) * level : release * fast + (1.0f - release) * level;
            slow = level > slow ? slowAtt * slow + (1.0f - slowAtt) * level : release * slow + (1.0f - release) * level;

            const float diff = juce::jmax (0.0f, gainToDb (fast + 1.0e-6f) - gainToDb (slow + 1.0e-6f));
            const float target = amount * 8.0f * std::tanh (diff / 10.0f); // up to about +/-7 dB on sharp attacks
            const float gc = std::abs (target) > std::abs (gainDb) ? gainAtt : gainRel;
            gainDb = gc * gainDb + (1.0f - gc) * target;
            const float g = active ? dbToGain (gainDb) : 1.0f;

            for (int c = 0; c < numCh; ++c)
                frame[c] = ch[c][i];
            delay.process (frame, numCh);
            for (int c = 0; c < numCh; ++c)
                ch[c][i] = frame[c] * g;
        }
    }

private:
    float fastAtt = 0, slowAtt = 0, release = 0, gainAtt = 0, gainRel = 0;
    float fast = 0, slow = 0, gainDb = 0;
    SlidingMax hold;
    DelayLine delay;
};

//==============================================================================
/** Eight-line feedback delay network reverb, tuned for subtle mastering ambience. */
class FdnReverb
{
public:
    static constexpr int numLines = 8;

    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        maxLen = (int) (0.13 * sr) + 8;
        for (auto& l : lines)
            l.assign ((size_t) maxLen, 0.0f);

        preMax = (int) (0.1 * sr) + 4;
        for (auto& p : pre)
            p.assign ((size_t) preMax, 0.0f);

        const double apMs[2][2] = { { 4.71, 6.83 }, { 5.27, 7.49 } };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 2; ++k)
                diffusers[(size_t) c][(size_t) k].assign ((size_t) juce::jmax (2, (int) (apMs[c][k] * 0.001 * sr)), 0.0f);

        const juce::dsp::ProcessSpec spec { sr, (juce::uint32) maxBlock, 1 };
        for (auto* f : { &lowCut[0], &lowCut[1], &highCut[0], &highCut[1] })
        {
            f->coefficients = new juce::dsp::IIR::Coefficients<float> (1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
            f->prepare (spec);
        }
        cachedLow = cachedHigh = -1.0f;
        reset();
    }

    void reset()
    {
        for (auto& l : lines) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& p : pre) std::fill (p.begin(), p.end(), 0.0f);
        for (auto& c : diffusers) for (auto& d : c) std::fill (d.begin(), d.end(), 0.0f);
        for (auto& f : lowCut) f.reset();
        for (auto& f : highCut) f.reset();
        damp.fill (0.0f);
        writePos = 0;
        prePos = 0;
        apPos = {};
    }

    void setParameters (float size01, float decaySeconds, float preDelayMs, float lowCutHz, float highCutHz, float width01)
    {
        static const double baseMs[numLines] = { 29.71, 37.13, 41.11, 43.73, 53.17, 59.33, 67.93, 73.37 };
        const double scale = 0.55 + 1.0 * juce::jlimit (0.0, 1.0, (double) size01);
        for (int i = 0; i < numLines; ++i)
        {
            len[(size_t) i] = juce::jlimit (16, maxLen - 2, (int) (baseMs[i] * 0.001 * sr * scale) | 1);
            feedback[(size_t) i] = (float) std::pow (10.0, -3.0 * len[(size_t) i] / (juce::jmax (0.1, (double) decaySeconds) * sr));
        }

        dampCoef = (float) std::exp (-juce::MathConstants<double>::twoPi * juce::jmin ((double) highCutHz * 1.3, sr * 0.45) / sr);
        preSamples = juce::jlimit (0, preMax - 2, (int) (preDelayMs * 0.001 * sr));
        width = juce::jlimit (0.0f, 1.0f, width01);

        const float nyq = (float) sr * 0.45f;
        if (! juce::exactlyEqual (lowCutHz, cachedLow))
        {
            cachedLow = lowCutHz;
            const auto c = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (sr, juce::jmin (lowCutHz, nyq), 0.7071f);
            for (auto& f : lowCut) *f.coefficients = c;
        }
        if (! juce::exactlyEqual (highCutHz, cachedHigh))
        {
            cachedHigh = highCutHz;
            const auto c = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass (sr, juce::jmin (highCutHz, nyq), 0.7071f);
            for (auto& f : highCut) *f.coefficients = c;
        }
    }

    /** Adds mix * reverb to the signal in place. */
    void process (float* const* ch, int numCh, int n, float mix) noexcept
    {
        const float householder = 2.0f / (float) numLines;
        const float apGain = 0.6f;

        for (int i = 0; i < n; ++i)
        {
            const float inL = ch[0][i];
            const float inR = numCh > 1 ? ch[1][i] : inL;

            // pre-delay
            pre[0][(size_t) prePos] = inL;
            pre[1][(size_t) prePos] = inR;
            const int readPre = (prePos - preSamples + preMax) % preMax;
            float x[2] = { pre[0][(size_t) readPre], pre[1][(size_t) readPre] };
            if (++prePos >= preMax) prePos = 0;

            // input diffusion (two Schroeder all-passes per side)
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < 2; ++k)
                {
                    auto& buf = diffusers[(size_t) c][(size_t) k];
                    auto& p = apPos[(size_t) c][(size_t) k];
                    const float d = buf[(size_t) p];
                    const float y = -apGain * x[c] + d;
                    buf[(size_t) p] = x[c] + apGain * y;
                    if (++p >= (int) buf.size()) p = 0;
                    x[c] = y;
                }

            // delay network
            float o[numLines];
            float sum = 0.0f;
            for (int l = 0; l < numLines; ++l)
            {
                const int r = (writePos - len[(size_t) l] + maxLen) % maxLen;
                float v = lines[(size_t) l][(size_t) r];
                damp[(size_t) l] = (1.0f - dampCoef) * v + dampCoef * damp[(size_t) l];
                o[l] = damp[(size_t) l] * feedback[(size_t) l];
                sum += o[l];
            }
            sum *= householder;
            for (int l = 0; l < numLines; ++l)
                lines[(size_t) l][(size_t) writePos] = o[l] - sum + x[l & 1] * 0.35f;
            if (++writePos >= maxLen) writePos = 0;

            float wetL = (o[0] - o[2] + o[4] - o[6]) * 0.5f;
            float wetR = (o[1] - o[3] + o[5] - o[7]) * 0.5f;

            wetL = highCut[0].processSample (lowCut[0].processSample (wetL));
            wetR = highCut[1].processSample (lowCut[1].processSample (wetR));

            const float m = 0.5f * (wetL + wetR);
            const float s = 0.5f * (wetL - wetR) * width;

            if (numCh > 1)
            {
                ch[0][i] = inL + mix * (m + s);
                ch[1][i] = inR + mix * (m - s);
            }
            else
            {
                ch[0][i] = inL + mix * m;
            }
        }
    }

private:
    double sr = 44100.0;
    int maxLen = 1024, preMax = 1024, writePos = 0, prePos = 0, preSamples = 0;
    float dampCoef = 0.5f, width = 1.0f, cachedLow = -1.0f, cachedHigh = -1.0f;
    std::array<std::vector<float>, numLines> lines;
    std::array<int, numLines> len {};
    std::array<float, numLines> feedback {}, damp {};
    std::array<std::vector<float>, 2> pre;
    std::array<std::array<std::vector<float>, 2>, 2> diffusers;
    std::array<std::array<int, 2>, 2> apPos {};
    std::array<juce::dsp::IIR::Filter<float>, 2> lowCut, highCut;
};

//==============================================================================
/** Lock-free ring of recent samples (mono sum) for the spectrum analyser. */
class AnalyserFeed
{
public:
    static constexpr int size = 8192;

    void push (const float* data, int n) noexcept
    {
        int w = writePos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            ring[(size_t) w] = data[i];
            w = (w + 1) & (size - 1);
        }
        writePos.store (w, std::memory_order_release);
    }

    /** Copies the most recent `count` samples, oldest first. */
    void copyLatest (float* dest, int count) const noexcept
    {
        const int w = writePos.load (std::memory_order_acquire);
        for (int i = 0; i < count; ++i)
            dest[i] = ring[(size_t) ((w - count + i + size) & (size - 1))];
    }

private:
    std::array<float, size> ring {};
    std::atomic<int> writePos { 0 };
};

} // namespace om
