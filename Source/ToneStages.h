// ToneStages.h: wet-path colour stages used by the crystal-type presets.
//   Color      band-focused analog saturation (Lows / Low-Mids / Highs)
//   Compressor stereo-linked feed-forward compressor with selectable ratio
//   AutoWah    resonant band-pass swept by an LFO (the "foot") plus an envelope follower
//   LowCut     output high-pass (0 Hz .. 1 kHz, 24 dB/oct), the very last thing in the chain
// Header-only, no framework dependencies.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace ssb
{
//==============================================================================
// Topology-preserving state-variable filter (Zavalishin / Simper).
struct SVF
{
    struct Out { double lp, bp, hp; };
    double ic1 = 0, ic2 = 0;

    void reset() { ic1 = ic2 = 0; }

    // g = tan(pi f / fs), k = 1/Q
    Out tick(double x, double g, double k)
    {
        const double a1 = 1.0 / (1.0 + g * (g + k));
        const double a2 = g * a1, a3 = g * a2;
        const double v3 = x - ic2;
        const double v1 = a1 * ic1 + a2 * v3;
        const double v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0 * v1 - ic1;
        ic2 = 2.0 * v2 - ic2;
        return { v2, v1, x - k * v1 - v2 };
    }
};

//==============================================================================
// Band-focused saturation: split out one band, drive it through an asymmetric
// (tube/transformer-ish, even + odd harmonics) curve, put it back. The rest of
// the spectrum passes untouched, so "Highs" adds sizzle without fuzzing the lows.
class Color
{
public:
    enum Band { Lows = 0, LowMids = 1, Highs = 2 };

    void prepare(double fs, int numChannels)
    {
        gLow = std::tan(3.14159265358979 * 180.0 / fs);
        gMid = std::tan(3.14159265358979 * 500.0 / fs);
        gHigh = std::tan(3.14159265358979 * std::min(3500.0, 0.4 * fs) / fs);
        ch.assign((size_t) std::max(1, numChannels), State {});
    }

    void reset()
    {
        for (auto& s : ch) { s.low.reset(); s.mid.reset(); s.high.reset(); }
    }

    // amount 0..1; w = smoothed band weights (Lows, LowMids, Highs)
    double process(int c, double x, double amount, const double* w)
    {
        State& s = ch[(size_t) c];
        const double lo = s.low.tick(x, gLow, kButter).lp;
        const double mid = s.mid.tick(x, gMid, kMid).bp * kMid; // unity peak
        const double hi = s.high.tick(x, gHigh, kButter).hp;
        if (amount < 1e-5) return x;

        const double band = w[0] * lo + w[1] * mid + w[2] * hi;
        const double drive = 1.0 + 15.0 * amount;          // up to ~+24 dB into the curve
        const double makeup = std::pow(drive, 0.35);       // band gets thicker as it's pushed
        const double sat = saturate(drive * band) / drive * makeup;
        const double engage = std::min(1.0, amount * 10.0); // smooth from exactly-off
        return x + engage * (sat - band);
    }

    // Asymmetric soft clip with unity slope at 0.
    static double saturate(double v)
    {
        constexpr double b = 0.2;
        const double tb = std::tanh(b);
        return (std::tanh(v + b) - tb) / (1.0 - tb * tb);
    }

private:
    struct State { SVF low, mid, high; };
    static constexpr double kButter = 1.41421356237;
    static constexpr double kMid = 1.0 / 0.7;
    double gLow = 0.01, gMid = 0.03, gHigh = 0.2;
    std::vector<State> ch;
};

//==============================================================================
// Feed-forward compressor, stereo-linked. Amount sets the threshold
// (0% = -6 dBFS .. 100% = -36 dBFS) and the auto make-up gain.
class Compressor
{
public:
    static constexpr double kRatios[4] = { 2.0, 4.0, 8.0, 20.0 };

    void prepare(double fs)
    {
        atk = 1.0 - std::exp(-1.0 / (0.010 * fs));
        rel = 1.0 - std::exp(-1.0 / (0.150 * fs));
        reset();
    }
    void reset() { envDb = -120.0; }

    double gainFor(double peak, double amount, double ratio)
    {
        const double inDb = 20.0 * std::log10(peak + 1e-9);
        envDb += (inDb > envDb ? atk : rel) * (inDb - envDb);  // smoothing in the log domain
        const double thr = -6.0 - 30.0 * amount;
        const double over = envDb - thr;
        const double slope = 1.0 - 1.0 / ratio;
        double gr = 0.0;
        if (over > kKnee) gr = over * slope;
        else if (over > -kKnee) gr = slope * (over + kKnee) * (over + kKnee) / (4.0 * kKnee);
        grDb = gr;
        const double makeup = -thr * slope * 0.4;
        return std::pow(10.0, (makeup - gr) / 20.0);
    }

    double gainReductionDb() const { return grDb; }

private:
    static constexpr double kKnee = 3.0;
    double atk = 0.01, rel = 0.001, envDb = -120.0, grDb = 0.0;
};

//==============================================================================
// Auto-wah: a resonant band-pass (Q ~5, the classic inductor-wah peak) whose
// centre sweeps ~350 Hz .. 2.2 kHz. The sweep is a rocking-foot LFO plus an
// envelope follower, so harder notes push the pedal further open.
class AutoWah
{
public:
    void prepare(double sampleRate, int numChannels)
    {
        fs = sampleRate;
        envAtk = 1.0 - std::exp(-1.0 / (0.004 * fs));
        envRel = 1.0 - std::exp(-1.0 / (0.180 * fs));
        posSmooth = 1.0 - std::exp(-1.0 / (0.008 * fs));
        filt.assign((size_t) std::max(1, numChannels), SVF {});
        reset();
    }

    void reset()
    {
        for (auto& f : filt) f.reset();
        phase = 0.0; env = 0.0; pos = 0.3;
        updateCoef();
    }

    // Call once per sample (shared by all channels).
    void tick(double peak, double rateHz)
    {
        phase += rateHz / fs;
        if (phase >= 1.0) phase -= 1.0;
        env += (peak > env ? envAtk : envRel) * (peak - env);
        const double foot = 0.5 - 0.5 * std::cos(6.283185307179586 * phase); // heel..toe..heel
        const double target = std::clamp(0.05 + 0.6 * foot + 0.8 * env, 0.0, 1.0);
        pos += posSmooth * (target - pos);
        updateCoef();
    }

    double process(int c, double x)
    {
        const auto o = filt[(size_t) c].tick(x, g, kQ);
        return 1.3 * (o.bp * kQ + 0.25 * o.lp);
    }

    double centreHz() const { return fc; }

private:
    void updateCoef()
    {
        fc = 350.0 * std::pow(2200.0 / 350.0, pos);
        g = std::tan(3.14159265358979 * fc / fs);
    }

    static constexpr double kQ = 1.0 / 5.0;
    double fs = 48000.0, envAtk = 0.1, envRel = 0.001, posSmooth = 0.01;
    double phase = 0, env = 0, pos = 0.3, fc = 700, g = 0.05;
    std::vector<SVF> filt;
};

//==============================================================================
// Output low cut: 4th-order (24 dB/oct) Butterworth high-pass, two SVF stages.
// Fully independent of everything else; it only ever sees the final output.
// At 0 Hz it is exactly transparent (it blends to the input below 10 Hz), and
// switching it on or off crossfades over ~10 ms so it never clicks.
class LowCut
{
public:
    void prepare(double sampleRate, int numChannels)
    {
        fs = sampleRate;
        freqSmooth = 1.0 - std::exp(-1.0 / (0.020 * fs));
        fadeCoef = 1.0 - std::exp(-1.0 / (0.010 * fs));
        st.assign((size_t) std::max(1, numChannels), State {});
    }

    void reset(bool on, double hz)
    {
        for (auto& s : st) { s.a.reset(); s.b.reset(); }
        enable = on ? 1.0 : 0.0;
        freq = hz;
        updateCoef();
    }

    // Once per sample, before processing the channels.
    void tick(bool on, double hz)
    {
        if (on && enable < 1e-6) // waking from fully off: start from clean state
            for (auto& s : st) { s.a.reset(); s.b.reset(); }
        enable += fadeCoef * ((on ? 1.0 : 0.0) - enable);
        freq += freqSmooth * (hz - freq);
        updateCoef();
    }

    double process(int c, double x)
    {
        if (enable < 1e-6) return x;
        State& s = st[(size_t) c];
        const double y = s.b.tick(s.a.tick(x, g, k1).hp, g, k2).hp;
        const double amt = enable * std::clamp(freq / 10.0, 0.0, 1.0);
        return x + amt * (y - x);
    }

private:
    void updateCoef()
    {
        const double f = std::clamp(freq, 1.0, 0.45 * fs);
        g = std::tan(3.14159265358979 * f / fs);
    }

    struct State { SVF a, b; };
    static constexpr double k1 = 1.8477590650225735; // 1/Q, Butterworth 4th order
    static constexpr double k2 = 0.7653668647301796;
    double fs = 48000.0, freqSmooth = 0.001, fadeCoef = 0.002, enable = 0.0, freq = 0.0, g = 0.0;
    std::vector<State> st;
};

//==============================================================================
// Output hi cut: 24 dB/oct Butterworth low-pass (two SVFs), last in the chain,
// after the low cut. Off by default. Range 500 Hz .. 20 kHz; at the top of the
// knob it is fully transparent (the effect fades in over 20 -> 16 kHz), so
// switching it on with the knob all the way up changes nothing.
class HighCut
{
public:
    static constexpr double kMaxHz = 20000.0;

    void prepare(double sampleRate, int numChannels)
    {
        fs = sampleRate;
        freqSmooth = 1.0 - std::exp(-1.0 / (0.020 * fs));
        fadeCoef = 1.0 - std::exp(-1.0 / (0.010 * fs));
        st.assign((size_t) std::max(1, numChannels), State {});
    }

    void reset(bool on, double hz)
    {
        for (auto& s : st) { s.a.reset(); s.b.reset(); }
        enable = on ? 1.0 : 0.0;
        freq = hz;
        updateCoef();
    }

    void tick(bool on, double hz)
    {
        if (on && enable < 1e-6)
            for (auto& s : st) { s.a.reset(); s.b.reset(); }
        enable += fadeCoef * ((on ? 1.0 : 0.0) - enable);
        freq += freqSmooth * (hz - freq);
        updateCoef();
    }

    double process(int c, double x)
    {
        if (enable < 1e-6) return x;
        State& s = st[(size_t) c];
        const double y = s.b.tick(s.a.tick(x, g, k1).lp, g, k2).lp;
        const double amt = enable * std::clamp(std::log(kMaxHz / std::max(freq, 1.0)) / std::log(1.25), 0.0, 1.0);
        return x + amt * (y - x);
    }

private:
    void updateCoef()
    {
        const double f = std::clamp(freq, 10.0, 0.45 * fs);
        g = std::tan(3.14159265358979 * f / fs);
    }

    struct State { SVF a, b; };
    static constexpr double k1 = 1.8477590650225735;
    static constexpr double k2 = 0.7653668647301796;
    double fs = 48000.0, freqSmooth = 0.001, fadeCoef = 0.002, enable = 0.0, freq = kMaxHz, g = 0.0;
    std::vector<State> st;
};

} // namespace ssb
