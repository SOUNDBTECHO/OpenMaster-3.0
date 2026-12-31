#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <numeric>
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
        b0z = (bs * k + b0) / norm;
        b1z = (b0 - bs * k) / norm;
        a1z = (a0 - as * k) / norm;
    }

    void reset() { x1 = y1 = 0.0; }

    // direct form I, so the curve can glide without clicks
    float process (float x) noexcept
    {
        const double y = b0z * x + b1z * x1 - a1z * y1;
        x1 = x;
        y1 = y;
        return (float) y;
    }

private:
    double b0z = 1.0, b1z = 0.0, a1z = 0.0, x1 = 0.0, y1 = 0.0;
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
/** Click-free on/off switch: a 0..1 mix that ramps over a few milliseconds. */
class Fade
{
public:
    void prepare (double sr, double ms = 12.0) { step = (float) (1.0 / juce::jmax (1.0, ms * 0.001 * sr)); }
    void snap (bool on) noexcept { value = on ? 1.0f : 0.0f; }
    bool isOff (bool on) const noexcept { return ! on && value <= 0.0f; }
    bool isSteadyOn (bool on) const noexcept { return on && value >= 1.0f; }
    float next (bool on) noexcept
    {
        value = on ? juce::jmin (1.0f, value + step) : juce::jmax (0.0f, value - step);
        return value;
    }

private:
    float step = 0.002f, value = 0.0f;
};

//==============================================================================
/** Two-stage look-ahead true-peak limiter.

    Structure (the split used by modern mastering limiters):
      1. Release stage  - slow and fully stereo-linked. It follows the average amount of
                          reduction the music needs, so sustained loudness is held steadily.
      2. Transient stage - removes only what the release stage left over. Fast recovery, and
                          its channels can be partly unlinked, so a hit on one side does not
                          pull the other side down.
    The stages add up in dB. The sum never falls below the reduction required anywhere in the
    look-ahead window, and it is smoothed by two moving averages that span exactly that window,
    so the ceiling holds without hard clipping.

    Detection reads an 8x windowed-sinc interpolation, so inter-sample peaks are limited too.
    The latency is the same for every style. */
class LookaheadLimiter
{
public:
    enum Style { clean = 0, punch, loud, numStyles };

    void prepare (double sampleRate, int maxChannels)
    {
        sr = sampleRate;
        channels = juce::jlimit (1, 2, maxChannels);
        maxLength = juce::jmax (16, (int) std::round (0.005 * sr));
        const int delayLen = maxLength - 1 + detectDelay;
        for (auto& c : state)
        {
            c.delay.assign ((size_t) delayLen, 0.0f);
            c.required.assign ((size_t) maxLength, 0.0f);
            c.box1.assign ((size_t) maxLength, 1.0);
            c.box2.assign ((size_t) maxLength, 1.0);
            c.window.prepare (maxLength + 1);
        }
        hold.prepare ((int) std::round (0.010 * sr));

        // 8x interpolator: 64-tap Kaiser-windowed sinc, one row per fractional position
        auto bessel = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
        const double beta = 6.0, half = taps / 2.0;
        for (int k = 1; k < phases; ++k)
        {
            double sum = 0.0;
            std::array<double, taps> row {};
            for (int i = 0; i < taps; ++i)
            {
                const double u = (double) k / phases - (i - (detectDelay - 1));
                const double sinc = std::sin (juce::MathConstants<double>::pi * u) / (juce::MathConstants<double>::pi * u);
                const double r = juce::jlimit (-1.0, 1.0, u / half);
                row[(size_t) i] = sinc * bessel (beta * std::sqrt (1.0 - r * r)) / bessel (beta);
                sum += row[(size_t) i];
            }
            for (int i = 0; i < taps; ++i)
                interp[(size_t) i][(size_t) k] = (float) (row[(size_t) i] / sum);
        }

        style = -1;
        setStyle (clean);
        reset();
    }

    void reset()
    {
        for (auto& c : state)
        {
            std::fill (c.delay.begin(), c.delay.end(), 0.0f);
            std::fill (c.required.begin(), c.required.end(), 0.0f);
            c.history.fill (0.0f);
            c.transientDb = 0.0f;
            c.window.reset();
            fillBoxes (c, 1.0);
        }
        hold.reset();
        slowDb = 0.0f;
        delayPos = requiredPos = historyPos = b1Pos = b2Pos = 0;
        minGain = 1.0f;
    }

    int getLatency() const noexcept { return maxLength - 1 + detectDelay; }

    void setParameters (float releaseMs, float transientLink01, int newStyle)
    {
        setStyle (juce::jlimit (0, (int) numStyles - 1, newStyle));
        slowRelease = coef (juce::jmax (10.0f, releaseMs) * 2.0);
        link = juce::jlimit (0.0f, 1.0f, transientLink01);
    }

    /** `drive` and `ceilingDb` hold one (smoothed) value per sample. */
    void process (float* const* ch, int numCh, int n, bool enabled, const float* drive, const float* ceilingDb) noexcept
    {
        numCh = juce::jmin (numCh, channels);
        for (int i = 0; i < n; ++i)
        {
            const float limitDb = ceilingDb[i] - safetyDb;
            const float limitLin = dbToGain (limitDb);

            // --- required reduction per channel, from the interpolated (true) peak
            float req[2] { 0.0f, 0.0f }, linked = 0.0f;
            for (int c = 0; c < numCh; ++c)
            {
                ch[c][i] *= drive[i];
                const float peak = truePeak (state[(size_t) c], ch[c][i]);
                req[c] = enabled && peak > limitLin ? gainToDb (peak) - limitDb : 0.0f;
                linked = juce::jmax (linked, req[c]);
            }
            historyPos = (historyPos + 1) & (taps - 1);

            // --- release stage: average reduction, always linked
            const float target = hold.process (linked);
            slowDb = target + (slowDb - target) * (target > slowDb ? slowAttack : slowRelease);
            if (slowDb < 1.0e-5f)
                slowDb = 0.0f;

            // --- transient stage per channel, then smoothing across the look-ahead window
            const int length = box1Len + box2Len;
            for (int c = 0; c < numCh; ++c)
            {
                auto& s = state[(size_t) c];
                const float own = req[c] + link * (linked - req[c]);

                // shorter look-ahead keeps the latency by delaying the control signal instead
                float r = own;
                if (length < maxLength)
                {
                    s.required[(size_t) requiredPos] = own;
                    r = s.required[(size_t) ((requiredPos - (maxLength - length) + maxLength) % maxLength)];
                }

                const float rest = juce::jmax (0.0f, s.window.process (r) - slowDb);
                s.transientDb = rest >= s.transientDb ? rest : rest + (s.transientDb - rest) * fastRelease;
                if (s.transientDb < 1.0e-5f)
                    s.transientDb = 0.0f;
                const float totalDb = slowDb + s.transientDb;
                const double g = totalDb > 0.0f ? (double) dbToGain (-totalDb) : 1.0;

                s.sum1 += g - s.box1[(size_t) b1Pos];
                s.box1[(size_t) b1Pos] = g;
                const double g1 = s.sum1 / (double) box1Len;
                s.sum2 += g1 - s.box2[(size_t) b2Pos];
                s.box2[(size_t) b2Pos] = g1;
                const float gain = juce::jmin (1.0f, (float) (s.sum2 / (double) box2Len));
                minGain = juce::jmin (minGain, gain);

                const float delayed = s.delay[(size_t) delayPos];
                s.delay[(size_t) delayPos] = ch[c][i];
                float y = delayed * gain;
                if (enabled)
                {
                    const float ceiling = dbToGain (ceilingDb[i]);
                    y = juce::jlimit (-ceiling, ceiling, y); // safety net, not part of the sound
                }
                ch[c][i] = y;
            }

            if (++b1Pos >= box1Len) { b1Pos = 0; for (auto& s : state) s.sum1 = std::accumulate (s.box1.begin(), s.box1.begin() + box1Len, 0.0); }
            if (++b2Pos >= box2Len) { b2Pos = 0; for (auto& s : state) s.sum2 = std::accumulate (s.box2.begin(), s.box2.begin() + box2Len, 0.0); }
            if (++requiredPos >= maxLength) requiredPos = 0;
            if (++delayPos >= maxLength - 1 + detectDelay) delayPos = 0;
        }
    }

    float getAndResetMinGain() noexcept
    {
        const float g = minGain;
        minGain = 1.0f;
        return g;
    }

private:
    static constexpr int taps = 64, detectDelay = taps / 2, phases = 8;
    static constexpr float safetyDb = 0.06f;

    struct Channel
    {
        std::vector<float> delay, required;
        std::vector<double> box1, box2;
        std::array<float, taps * 2> history {};
        SlidingMax window;
        float transientDb = 0.0f;
        double sum1 = 0.0, sum2 = 0.0;
    };

    float coef (double ms) const { return (float) std::exp (-1.0 / (juce::jmax (0.1, ms) * 0.001 * sr)); }

    /** Peak of the 8x interpolated signal between the two samples around the detection point. */
    float truePeak (Channel& s, float x) noexcept
    {
        // the history is written twice, so the last `taps` samples are always contiguous
        s.history[(size_t) historyPos] = s.history[(size_t) (historyPos + taps)] = x;
        const float* h = s.history.data() + historyPos + 1;
        float peak = juce::jmax (std::abs (h[detectDelay - 1]), std::abs (h[detectDelay]));
        std::array<float, phases> acc {};
        for (int t = 0; t < taps; ++t)      // all fractional positions in parallel (vectorises)
            for (int k = 0; k < phases; ++k)
                acc[(size_t) k] += h[t] * interp[(size_t) t][(size_t) k];
        for (float v : acc)
            peak = juce::jmax (peak, std::abs (v));
        return peak;
    }

    void fillBoxes (Channel& c, double gain)
    {
        std::fill (c.box1.begin(), c.box1.end(), gain);
        std::fill (c.box2.begin(), c.box2.end(), gain);
        c.sum1 = gain * box1Len;
        c.sum2 = gain * box2Len;
    }

    void setStyle (int newStyle)
    {
        if (newStyle == style)
            return;
        // look-ahead (ms), attack of the release stage (ms), recovery of the transient stage (ms);
        // tuned by comparing gain movement and distortion at equal loudness
        static constexpr double table[numStyles][3] = { { 4.0, 120.0, 30.0 }, { 2.5, 250.0, 20.0 }, { 1.5, 250.0, 12.0 } };
        style = newStyle;
        const int length = juce::jlimit (8, maxLength, (int) std::round (table[style][0] * 0.001 * sr));

        std::array<double, 2> current { 1.0, 1.0 };
        for (size_t c = 0; c < state.size(); ++c)
            if (box2Len > 0)
                current[c] = juce::jlimit (0.0, 1.0, state[c].sum2 / box2Len);

        box1Len = length / 2;
        box2Len = length - box1Len;
        b1Pos = b2Pos = 0;
        for (size_t c = 0; c < state.size(); ++c)
        {
            state[c].window.prepare (length + 1);
            fillBoxes (state[c], current[c]);   // continue from the present gain, so switching does not click
        }
        slowAttack = coef (table[style][1]);
        fastRelease = coef (table[style][2]);
    }

    double sr = 44100.0;
    int channels = 2, maxLength = 240, box1Len = 0, box2Len = 0, style = -1;
    int delayPos = 0, requiredPos = 0, historyPos = 0, b1Pos = 0, b2Pos = 0;
    float link = 0.75f, slowDb = 0.0f, minGain = 1.0f;
    float slowAttack = 0.999f, slowRelease = 0.9999f, fastRelease = 0.999f;
    std::array<Channel, 2> state;
    SlidingMax hold;
    std::array<std::array<float, phases>, taps> interp {};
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

    double magnitudeDb (double hz, double sr) const
    {
        const auto z = std::polar (1.0, -juce::MathConstants<double>::twoPi * hz / sr);
        return 20.0 * std::log10 (std::abs ((b0 + z * (b1 + z * b2)) / (1.0 + z * (a1 + z * a2))) + 1.0e-12);
    }
};

//==============================================================================
/** EQ curves that keep their analogue shape up to Nyquist.

    The usual bilinear ("cookbook") filters squeeze bells and shelves near Nyquist: at 44.1 kHz
    an air shelf becomes narrower and steeper than on an analogue EQ. These designs follow
    M. Vicanek, "Matched Second Order Digital Filters" (2016) and "Matched Two-Pole Digital
    Shelving Filters" (2024). Cuts are exact mirror images of boosts. */
namespace eq
{
    inline Biquad inverse (const Biquad& f)
    {
        Biquad r;
        r.b0 = 1.0 / f.b0;       r.b1 = f.a1 / f.b0;  r.b2 = f.a2 / f.b0;
        r.a1 = f.b1 / f.b0;      r.a2 = f.b2 / f.b0;
        return r;
    }

    inline Biquad bell (double sr, double hz, double q, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-4) return {};
        if (gainDb < 0.0) return inverse (bell (sr, hz, q, -gainDb));

        const double G = std::pow (10.0, gainDb / 20.0);
        const double w0 = juce::MathConstants<double>::twoPi * juce::jmin (hz, sr * 0.49) / sr;
        const double d = 0.5 / (q * std::sqrt (G));
        Biquad f;
        f.a1 = d <= 1.0 ? -2.0 * std::exp (-d * w0) * std::cos (std::sqrt (1.0 - d * d) * w0)
                        : -2.0 * std::exp (-d * w0) * std::cosh (std::sqrt (d * d - 1.0) * w0);
        f.a2 = std::exp (-2.0 * d * w0);

        const double p1 = std::pow (std::sin (0.5 * w0), 2.0), p0 = 1.0 - p1, p2 = 4.0 * p0 * p1;
        const double A0 = std::pow (1.0 + f.a1 + f.a2, 2.0), A1 = std::pow (1.0 - f.a1 + f.a2, 2.0), A2 = -4.0 * f.a2;
        const double R1 = (A0 * p0 + A1 * p1 + A2 * p2) * G * G;
        const double R2 = (-A0 + A1 + 4.0 * (p0 - p1) * A2) * G * G;
        const double B0 = A0;
        const double B2 = (R1 - R2 * p1 - B0) / (4.0 * p1 * p1);
        const double B1 = juce::jmax (0.0, R2 + B0 + 4.0 * (p1 - p0) * B2);
        const double W = 0.5 * (std::sqrt (B0) + std::sqrt (B1));
        f.b0 = 0.5 * (W + std::sqrt (juce::jmax (0.0, W * W + B2)));
        f.b1 = 0.5 * (std::sqrt (B0) - std::sqrt (B1));
        f.b2 = -B2 / (4.0 * f.b0);
        return f;
    }

    inline Biquad highShelf (double sr, double hz, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-4) return {};
        if (gainDb < 0.0) return inverse (highShelf (sr, hz, -gainDb));

        const double G = std::pow (10.0, gainDb / 20.0), fc = juce::jmin (hz / (0.5 * sr), 0.98), fc4 = std::pow (fc, 4.0);
        const double hNy = (fc4 + G) / (fc4 + 1.0 / G);
        const double points[2] { fc / std::sqrt (0.160 + 1.543 * fc * fc), fc / std::sqrt (0.947 + 3.806 * fc * fc) };
        double c[2][2], d[2];
        for (int i = 0; i < 2; ++i)
        {
            const double f4 = std::pow (points[i], 4.0);
            const double phi = std::pow (std::sin (0.5 * juce::MathConstants<double>::pi * points[i]), 2.0);
            const double h = (fc4 + f4 * G) / (fc4 + f4 / G);
            d[i] = (h - 1.0) * (1.0 - phi);
            c[i][0] = -phi * d[i];
            c[i][1] = phi * phi * (hNy - h);
        }
        const double alpha1 = (c[1][1] * d[0] - c[0][1] * d[1]) / (c[0][0] * c[1][1] - c[0][1] * c[1][0]);
        const double alpha2 = (d[0] - c[0][0] * alpha1) / c[0][1];
        const double A1 = alpha2, A2 = 0.25 * (alpha1 - alpha2), B1 = hNy * alpha2, B2 = 0.25 * (alpha1 - B1);
        const double V = 0.5 * (1.0 + std::sqrt (juce::jmax (0.0, A1))), W = 0.5 * (1.0 + std::sqrt (juce::jmax (0.0, B1)));
        const double a0 = 0.5 * (V + std::sqrt (juce::jmax (0.0, V * V + A2)));
        const double b0 = 0.5 * (W + std::sqrt (juce::jmax (0.0, W * W + B2)));
        Biquad f;
        f.b0 = b0 / a0;
        f.b1 = (1.0 - W) / a0;
        f.b2 = -B2 / (4.0 * b0) / a0;
        f.a1 = (1.0 - V) / a0;
        f.a2 = -A2 / (4.0 * a0) / a0;
        return f;
    }

    /** Baxandall-style "air" band: a gentle 6 dB/oct curve that reaches half the gain at `hz`, the full
        gain one octave higher and still keeps rising, instead of flattening out like a shelf.
        First order, fitted to the analogue curve at DC, `hz` and one octave above. */
    inline Biquad air (double sr, double hz, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-4) return {};
        if (gainDb < 0.0) return inverse (air (sr, hz, -gainDb));

        const double G = std::pow (10.0, gainDb / 20.0);
        const double x2 = (G - 1.0) / (1.0 - 1.0 / (G * G)); // squared ratio of hz to the zero frequency
        const double nyq = 0.5 * sr, f1 = juce::jmin (hz, 0.8 * nyq), f2 = juce::jmin (2.0 * hz, 0.96 * nyq);
        auto target = [&] (double f) { const double u = x2 * f * f / (hz * hz); return (1.0 + u) / (1.0 + u / (G * G * G)); };
        auto phi = [&] (double f) { return std::pow (std::sin (juce::MathConstants<double>::pi * f / sr), 2.0); };

        // |H|^2 = ((1 - phi) + B phi) / ((1 - phi) + A phi)
        const double h1 = target (f1), h2 = target (f2), p1 = phi (f1), p2 = phi (f2);
        const double d1 = (1.0 - p1) * (1.0 - h1) / p1, d2 = (1.0 - p2) * (1.0 - h2) / p2; // A h - B = d
        const double A = juce::jmax (1.0e-4, (d1 - d2) / (h1 - h2)), B = juce::jmax (1.0e-4, A * h1 - d1);
        const double a0 = 0.5 * (1.0 + std::sqrt (A));
        Biquad f;
        f.b0 = 0.5 * (1.0 + std::sqrt (B)) / a0;
        f.b1 = 0.5 * (1.0 - std::sqrt (B)) / a0;
        f.a1 = 0.5 * (1.0 - std::sqrt (A)) / a0;
        return f;
    }

    // Below ~500 Hz the bilinear transform has no audible warping, so these stay with the cookbook.
    inline Biquad fromCookbook (const std::array<double, 6>& c)
    {
        Biquad f;
        f.b0 = c[0] / c[3]; f.b1 = c[1] / c[3]; f.b2 = c[2] / c[3];
        f.a1 = c[4] / c[3]; f.a2 = c[5] / c[3];
        return f;
    }

    inline Biquad lowShelf (double sr, double hz, double gainDb)
    {
        if (std::abs (gainDb) < 1.0e-4) return {};
        return fromCookbook (juce::dsp::IIR::ArrayCoefficients<double>::makeLowShelf (sr, hz, 0.70710678, std::pow (10.0, gainDb / 20.0)));
    }

    inline Biquad highPass (double sr, double hz)
    {
        return fromCookbook (juce::dsp::IIR::ArrayCoefficients<double>::makeHighPass (sr, hz, 0.70710678));
    }
}

/** One EQ band whose frequency, gain and Q glide to new values instead of jumping. */
class EqBand
{
public:
    enum class Shape { highPass, lowShelf, bell, highShelf, air, bandPass };

    void prepare (double sampleRate, Shape newShape)
    {
        sr = sampleRate;
        shape = newShape;
        glide = 1.0 - std::exp (-(double) stepSize / (0.015 * sr));
        fresh = true;
        for (auto& m : memory) m = {};
    }

    void setTarget (double hz, double gainDb, double q)
    {
        target = { std::log (hz), gainDb, std::log (q) };
        if (fresh) { current = target; update(); fresh = false; }
    }

    void process (float* const* ch, int numCh, int n) noexcept
    {
        for (int start = 0; start < n; start += stepSize)
        {
            if (current != target)
            {
                bool close = true;
                for (size_t k = 0; k < 3; ++k)
                {
                    current[k] += glide * (target[k] - current[k]);
                    close = close && std::abs (target[k] - current[k]) < 1.0e-4;
                }
                if (close) current = target;
                update();
            }
            const int end = juce::jmin (n, start + stepSize);
            for (int c = 0; c < numCh; ++c)
                for (int i = start; i < end; ++i)
                    ch[c][i] = (float) memory[(size_t) c].process (filter, (double) ch[c][i]);
        }
    }

    static Biquad design (Shape shape, double sr, double hz, double gainDb, double q)
    {
        hz = juce::jmin (hz, sr * 0.45);
        switch (shape)
        {
            case Shape::highPass:  return eq::highPass (sr, hz);
            case Shape::lowShelf:  return eq::lowShelf (sr, hz, gainDb);
            case Shape::bell:      return eq::bell (sr, hz, q, gainDb);
            case Shape::highShelf: return eq::highShelf (sr, hz, gainDb);
            case Shape::air:       return eq::air (sr, hz, gainDb);
            case Shape::bandPass:  return eq::fromCookbook (juce::dsp::IIR::ArrayCoefficients<double>::makeBandPass (sr, hz, q));
        }
        return {};
    }

private:
    static constexpr int stepSize = 8;

    void update()
    {
        filter = design (shape, sr, std::exp (current[0]), current[1], std::exp (current[2]));
    }

    double sr = 44100.0, glide = 0.1;
    Shape shape = Shape::bell;
    bool fresh = true;
    std::array<double, 3> current {}, target {};
    Biquad filter;

    /** Direct form I: its memory is plain signal history, so moving the coefficients leaves no thump or click. */
    struct Memory
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        double process (const Biquad& f, double x) noexcept
        {
            const double y = f.b0 * x + f.b1 * x1 + f.b2 * x2 - f.a1 * y1 - f.a2 * y2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };
    std::array<Memory, 2> memory;
};

//==============================================================================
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
            if (std::abs (gainDb) < 1.0e-5f)
                gainDb = 0.0f;
            const float g = juce::exactlyEqual (gainDb, 0.0f) ? 1.0f : dbToGain (gainDb);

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
        fresh = true;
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
            targetLen[(size_t) i] = (float) juce::jlimit (16, maxLen - 3, (int) (baseMs[i] * 0.001 * sr * scale) | 1);
            if (fresh)
                len[(size_t) i] = targetLen[(size_t) i];
            feedback[(size_t) i] = (float) std::pow (10.0, -3.0 * targetLen[(size_t) i] / (juce::jmax (0.1, (double) decaySeconds) * sr));
        }

        fresh = false;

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
    void process (float* const* ch, int numCh, int n, const float* mixPerSample) noexcept
    {
        const float householder = 2.0f / (float) numLines;
        const float apGain = 0.6f;

        for (int i = 0; i < n; ++i)
        {
            const float mix = mixPerSample[i];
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
                // the room size glides (max 1 sample of delay per 20), so turning Size does not click
                auto& d = len[(size_t) l];
                d += juce::jlimit (-0.05f, 0.05f, targetLen[(size_t) l] - d);
                const int whole = (int) d;
                const float frac = d - (float) whole;
                const auto& line = lines[(size_t) l];
                float v = line[(size_t) ((writePos - whole + maxLen) % maxLen)];
                if (frac > 0.0f)
                    v += frac * (line[(size_t) ((writePos - whole - 1 + maxLen) % maxLen)] - v);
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
    std::array<float, numLines> len {}, targetLen {};
    bool fresh = true;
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
    static constexpr int size = 1 << 15; // several FFT frames, so reading never overlaps the write position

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

//==============================================================================
/** Spectrum on a logarithmic grid: 8192-point FFT, 1/6-octave averaging, 4.5 dB/oct slope. */
class BandSpectrum
{
public:
    static constexpr int fftOrder = 13, fftSize = 1 << fftOrder, numPoints = 320;

    BandSpectrum() : data ((size_t) fftSize * 2, 0.0f), prefix ((size_t) fftSize / 2 + 2, 0.0) {}

    static float frequency (int point) { return 20.0f * std::pow (1000.0f, (float) point / (float) (numPoints - 1)); }

    /** Analyses `fftSize` samples into `numPoints` power values. Returns the total power of the frame. */
    double analyse (const float* samples, double rate, float* power)
    {
        std::fill (data.begin(), data.end(), 0.0f);
        std::copy_n (samples, fftSize, data.begin());
        window.multiplyWithWindowingTable (data.data(), (size_t) fftSize);
        fft.performFrequencyOnlyForwardTransform (data.data());

        static constexpr int bins = fftSize / 2; // static: MSVC wants a capture for a plain local constant used in the lambda below
        const double norm = 4.0 / (double) fftSize;
        // cumulative power, so any fractional-octave band can be averaged in O(1)
        prefix[0] = 0.0;
        for (int b = 0; b < bins; ++b)
        {
            const double m = (double) data[(size_t) b] * norm;
            prefix[(size_t) b + 1] = prefix[(size_t) b] + m * m;
        }
        prefix[(size_t) bins + 1] = prefix[(size_t) bins];

        auto cumulative = [this] (double binPos)
        {
            binPos = juce::jlimit (0.0, (double) bins, binPos);
            const int i = (int) binPos;
            return prefix[(size_t) i] + (binPos - i) * (prefix[(size_t) i + 1] - prefix[(size_t) i]);
        };

        const double binPerHz = fftSize / rate, halfBand = std::pow (2.0, 1.0 / 12.0);
        for (int p = 0; p < numPoints; ++p)
        {
            const double f = 20.0 * std::pow (1000.0, (double) p / (numPoints - 1));
            double lo = f / halfBand * binPerHz, hi = f * halfBand * binPerHz;
            if (hi - lo < 1.0)
            {
                lo = f * binPerHz - 0.5;
                hi = lo + 1.0;
            }
            power[p] = (float) ((cumulative (hi + 0.5) - cumulative (lo + 0.5)) / (hi - lo) * std::pow (f / 1000.0, 4.5 / 3.0103));
        }
        return prefix[(size_t) bins];
    }

private:
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
    std::vector<float> data;
    std::vector<double> prefix;
};

//==============================================================================
/** How much level each frequency region loses when the master is played in mono. */
class MonoLossMeter
{
public:
    void prepare (double sampleRate)
    {
        sr = sampleRate;
        for (auto& f : low)  f = eq::fromCookbook (juce::dsp::IIR::ArrayCoefficients<double>::makeLowPass (sr, 150.0, 0.7071));
        for (auto& f : high) f = eq::highPass (sr, 4000.0);
        reset();
    }

    void reset() { mid.fill (0.0); side.fill (0.0); }

    void process (const float* l, const float* r, int n) noexcept
    {
        const double keep = std::exp (-(double) n / (3.0 * sr));
        for (size_t b = 0; b < 3; ++b) { mid[b] *= keep; side[b] *= keep; }
        for (int i = 0; i < n; ++i)
        {
            const double in[2] { 0.5 * ((double) l[i] + r[i]), 0.5 * ((double) l[i] - r[i]) };
            for (size_t k = 0; k < 2; ++k)
            {
                const double lo = low[k].process (in[k]), hi = high[k].process (in[k]), m = in[k] - lo - hi;
                auto& e = k == 0 ? mid : side;
                e[0] += lo * lo; e[1] += m * m; e[2] += hi * hi;
            }
        }
    }

    /** dB, 0 = nothing lost, -3 = unrelated channels, below that = cancellation. Bands: <150 Hz, mids, >4 kHz. */
    float getLossDb (int band) const noexcept
    {
        const auto b = (size_t) band;
        const double e = mid[b] + side[b], all = mid[0] + mid[1] + mid[2] + side[0] + side[1] + side[2];
        if (e < 1.0e-9 || e < 0.002 * all)
            return 0.0f; // nothing worth mentioning in this region
        return (float) (10.0 * std::log10 (mid[b] / e + 1.0e-4));
    }

private:
    double sr = 44100.0;
    std::array<Biquad, 2> low, high;
    std::array<double, 3> mid {}, side {};
};

//==============================================================================
/** Finds flat tops: waveforms cut off by a clipper before they reached the plug-in, at any gain. */
class ClipDetector
{
public:
    void reset() noexcept { peak = 0.0f; count = 0; run[0] = run[1] = 0; last[0] = last[1] = 0.0f; }

    void process (const float* const* ch, int numCh, int n) noexcept
    {
        for (int c = 0; c < numCh; ++c)
            for (int i = 0; i < n; ++i)
            {
                const float x = ch[c][i], a = std::abs (x);
                if (a > peak * 1.0001f)
                {
                    if (a > peak * 1.02f) count = 0; // what came before was not the ceiling
                    peak = a;
                }
                const bool flat = a > 0.05f && a >= 0.995f * peak && std::abs (x - last[c]) <= 1.0e-5f * a;
                run[c] = flat ? run[c] + 1 : 0;
                if (run[c] == 3) ++count; // four equal samples in a row at the very top
                last[c] = x;
            }
    }

    float peak = 0.0f;
    int count = 0;

private:
    int run[2] {};
    float last[2] {};
};

//==============================================================================
/** Lock-free history of level and gain reduction for the dynamics display. */
class HistoryFeed
{
public:
    struct Frame { float outPeak = 0.0f, limiterDb = 0.0f, compDb = 0.0f, shortTerm = -100.0f; };
    static constexpr int size = 1024, framesPerSecond = 60;

    void prepare (double sr) { hop = juce::jmax (1, (int) (sr / framesPerSecond)); count = 0; current = {}; }

    /** Adds one audio chunk (already reduced to its extremes); emits a frame every 1/60 s. */
    void push (int numSamples, float outPeak, float limiterDb, float compDb, float shortTerm) noexcept
    {
        current.outPeak = juce::jmax (current.outPeak, outPeak);
        current.limiterDb = juce::jmin (current.limiterDb, limiterDb);
        current.compDb = juce::jmin (current.compDb, compDb);
        current.shortTerm = shortTerm;
        for (count += numSamples; count >= hop; count -= hop)
        {
            const int w = written.load (std::memory_order_relaxed);
            auto& slot = frames[(size_t) (w & (size - 1))];
            slot[0].store (current.outPeak, std::memory_order_relaxed);
            slot[1].store (current.limiterDb, std::memory_order_relaxed);
            slot[2].store (current.compDb, std::memory_order_relaxed);
            slot[3].store (current.shortTerm, std::memory_order_relaxed);
            written.store (w + 1, std::memory_order_release);
            if (count < 2 * hop)
                current = {};
        }
    }

    int getWritten() const noexcept { return written.load (std::memory_order_acquire); }

    /** Frame `age` steps back from the newest one. */
    Frame get (int newest, int age) const noexcept
    {
        const int i = newest - 1 - age;
        if (i < 0) return {};
        const auto& s = frames[(size_t) (i & (size - 1))];
        return { s[0].load (std::memory_order_relaxed), s[1].load (std::memory_order_relaxed),
                 s[2].load (std::memory_order_relaxed), s[3].load (std::memory_order_relaxed) };
    }

private:
    int hop = 800, count = 0;
    Frame current;
    std::atomic<int> written { 0 };
    std::array<std::array<std::atomic<float>, 4>, size> frames {};
};

} // namespace om
