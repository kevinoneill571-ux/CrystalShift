// Modulation.h: LFOs modelled on the controls of Ableton Live's LFO device:
// nine waveforms, Shape, Steps, Hz or tempo-synced Rate, Depth, Offset, Phase,
// Jitter, Smooth, Bipolar/Unipolar, Hold and Retrigger.
// Header-only, no framework dependencies.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ssb
{
enum class LfoWave { Sine = 0, Up, Down, Triangle, Square, Random, Bin, Stray, Glider };

// Tempo-synced divisions, in quarter-note beats (4/4).
constexpr int kNumSyncDivisions = 15;
constexpr double kSyncBeats[kNumSyncDivisions] = { 32.0, 16.0, 8.0, 4.0, 2.0, 4.0 / 3.0, 1.0, 2.0 / 3.0,
                                                   0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.125 };
constexpr const char* kSyncNames[kNumSyncDivisions] = { "8 bars", "4 bars", "2 bars", "1 bar", "1/2", "1/2T", "1/4", "1/4T",
                                                        "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32" };

struct LfoSettings
{
    int wave = 0;           // LfoWave
    double shape = 0.0;     // -1..1: skews the cycle (pulse width for Square)
    int steps = 0;          // 0 = off, 2..24 = staircase
    bool sync = false;      // false = Hz, true = tempo divisions
    double rateHz = 1.0;
    int syncIndex = 6;      // 1/4
    double depth = 0.0;     // 0..1
    double offset = 0.0;    // -1..1
    double phase = 0.0;     // 0..1 start position in the cycle
    double jitter = 0.0;    // 0..1
    double smooth = 0.0;    // 0..1
    bool unipolar = false;
    bool hold = false;
    bool on = true;         // the plug-in's LFO power switch: off = no modulation at all
    int target = 0;         // ModTarget: what this LFO modulates (0 = Off)
};

//==============================================================================
// LFO destinations. Each LFO can modulate any control in the plugin. Modulation
// works in knob space, like Ableton's mapping: at full Depth the LFO sweeps the
// whole knob range around wherever the knob is set (then clamps at the ends).
// The last two entries point at the *other* LFO's Rate and Depth.
enum class ModTarget
{
    Off = 0, Detune, Spread, Bandwidth, IfShift, Poles, Ripple,
    Sideband, Drive, Feedback, Color, ColorBand,
    Comp, Ratio, Nuke, Wah, WahRate,
    Mix, Output, LowCut, LowCutFreq,
    OtherLfoRate, OtherLfoDepth,
    HiCut, HiCutFreq,   // added later: kept at the end so saved sessions keep their targets
    Liquid, Gap, Exchange, Lattice, Coherence, // spin liquid (later still)
    Temperature, VisonHop,                     // spin liquid, second round
    Spurs, ModeHop, Field, TimeCrystal, Melt,  // quantum row
    Count
};
constexpr int kNumModTargets = (int) ModTarget::Count;

// Display name for LFO `lfoIndex` (0 or 1); the cross-LFO entries name the other one.
inline const char* modTargetName(int t, int lfoIndex)
{
    static constexpr const char* names[kNumModTargets] = {
        "OFF", "Detune", "Spread", "Bandwidth", "IF Shift", "Poles", "Ripple",
        "Sideband", "Drive", "Feedback", "Color", "Color Band",
        "Comp", "Ratio", "Nuke", "Wah", "Wah Rate",
        "Mix", "Output", "Low Cut", "Low Cut Freq",
        "", "",
        "Hi Cut", "Hi Cut Freq",
        "Liquid", "Gap", "Exchange J", "Lattice", "Coherence",
        "Temperature", "Vison Hop",
        "Spurs", "Mode Hop", "Field", "Time Crystal", "Melt"
    };
    if (t == (int) ModTarget::OtherLfoRate) return lfoIndex == 0 ? "LFO 2 Rate" : "LFO 1 Rate";
    if (t == (int) ModTarget::OtherLfoDepth) return lfoIndex == 0 ? "LFO 2 Depth" : "LFO 1 Depth";
    return (t >= 0 && t < kNumModTargets) ? names[t] : "OFF";
}

// A control's knob mapping (mirrors the plugin's parameter ranges and skews), so
// modulation can be added in knob space and mapped back to a value.
struct ModRange
{
    enum Kind { Lin, Skew, SymSkew, Log };
    Kind kind;
    double lo, hi, skew = 1.0;

    double toNorm(double v) const
    {
        v = std::clamp(v, lo, hi);
        switch (kind)
        {
            case Log: return std::log(v / lo) / std::log(hi / lo);
            case Skew: return std::pow((v - lo) / (hi - lo), skew);
            case SymSkew:
            {
                const double d = 2.0 * (v - lo) / (hi - lo) - 1.0;
                return 0.5 * (1.0 + std::copysign(std::pow(std::abs(d), skew), d));
            }
            default: return (v - lo) / (hi - lo);
        }
    }
    double fromNorm(double p) const
    {
        p = std::clamp(p, 0.0, 1.0);
        switch (kind)
        {
            case Log: return lo * std::pow(hi / lo, p);
            case Skew: return lo + (hi - lo) * std::pow(p, 1.0 / skew);
            case SymSkew:
            {
                const double d = 2.0 * p - 1.0;
                return lo + (hi - lo) * 0.5 * (1.0 + std::copysign(std::pow(std::abs(d), 1.0 / skew), d));
            }
            default: return lo + (hi - lo) * p;
        }
    }
    // base value moved by m (in knob-space units, -1..1 = full range)
    double apply(double base, double m) const { return m == 0.0 ? base : fromNorm(toNorm(base) + m); }
};

class Lfo
{
public:
    void prepare(double sampleRate, std::uint32_t seed)
    {
        fs = sampleRate;
        rng = seed ? seed : 0x9e3779b9u;
        reset();
    }

    void reset()
    {
        acc = 0.0;
        lastPhase = 2.0; // forces "new cycle" on the first tick
        lastStep = -1;
        held = rnd(); prev = rnd(); next = rnd(); jit = 0.0;
        out = 0.0;
        curPhase = 0.0;
        curWave = 0.0;
    }

    void retrigger() { acc = 0.0; lastPhase = 2.0; }

    // ppq < 0 means the host transport isn't running.
    double tick(const LfoSettings& s, double bpm, double ppq)
    {
        double rate, pos;
        if (s.sync)
        {
            const double beats = kSyncBeats[std::clamp(s.syncIndex, 0, kNumSyncDivisions - 1)];
            rate = std::max(1.0, bpm) / 60.0 / beats;
            if (ppq >= 0.0 && ! s.hold)
                acc = ppq / beats - std::floor(ppq / beats); // locked to the song position
            else if (! s.hold)
                acc += rate / fs;
        }
        else
        {
            rate = s.rateHz;
            if (! s.hold) acc += rate / fs;
        }
        if (acc >= 1.0) acc -= std::floor(acc);
        pos = acc + s.phase;
        double p = pos - std::floor(pos);

        if (! s.hold)
        {
            const bool newCycle = p < lastPhase;
            lastPhase = p;
            if (newCycle)
            {
                held = rnd();
                prev = next;
                next = rnd();
            }
            const int step = (int) (p * 16.0);
            if (step != lastStep) { lastStep = step; jit = rnd(); }

            const auto wave = (LfoWave) std::clamp(s.wave, 0, 8);
            double pq = p;
            const bool stepped = s.steps >= 2 && wave != LfoWave::Square && wave != LfoWave::Random && wave != LfoWave::Bin;
            if (stepped) pq = std::floor(p * s.steps) / s.steps;
            curWave = shapeValue(wave, pq, s.shape, held, prev, next);
            curPhase = p;
        }

        double v = std::clamp(curWave + s.jitter * jit, -1.0, 1.0);
        if (s.unipolar) v = 0.5 * v + 0.5;
        const double target = std::clamp(s.offset + s.depth * v, -1.0, 1.0);

        // Smooth: up to half a cycle of slew; a 2 ms floor keeps hard edges click-free.
        const double tau = 0.002 + s.smooth * s.smooth * 0.5 / std::max(rate, 0.01);
        out += (1.0 - std::exp(-1.0 / (std::min(tau, 4.0) * fs))) * (target - out);
        return out;
    }

    double value() const { return out; }
    double phase() const { return curPhase; }

    // Deterministic part of each waveform, -1..1. For the random waves the
    // caller supplies the held/previous/next random values (also -1..1).
    static double shapeValue(LfoWave w, double p, double shape, double held = 0.0, double prev = -0.6, double next = 0.6)
    {
        const double pk = 0.5 + 0.45 * std::clamp(shape, -1.0, 1.0); // skew point
        auto warp = [pk](double x) { return x < pk ? 0.5 * x / pk : 0.5 + 0.5 * (x - pk) / (1.0 - pk); };
        switch (w)
        {
            case LfoWave::Sine:     return std::sin(6.283185307179586 * warp(p));
            case LfoWave::Up:       return 2.0 * warp(p) - 1.0;
            case LfoWave::Down:     return 1.0 - 2.0 * warp(p);
            case LfoWave::Triangle: return p < pk ? -1.0 + 2.0 * p / pk : 1.0 - 2.0 * (p - pk) / (1.0 - pk);
            case LfoWave::Square:   return p < pk ? 1.0 : -1.0;
            case LfoWave::Random:   return held;
            case LfoWave::Bin:      return held >= 0.0 ? 1.0 : -1.0;
            case LfoWave::Stray:    return prev + (next - prev) * (0.5 - 0.5 * std::cos(3.141592653589793 * p));
            case LfoWave::Glider:
            {
                const double g = std::clamp((p - 0.6) / 0.4, 0.0, 1.0); // hold, then glide to the next value
                return prev + (next - prev) * g;
            }
        }
        return 0.0;
    }

private:
    double rnd() // xorshift32 -> -1..1
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (double) rng / 2147483647.5 - 1.0;
    }

    double fs = 48000.0;
    std::uint32_t rng = 1;
    double acc = 0, lastPhase = 2, held = 0, prev = 0, next = 0, jit = 0, out = 0, curPhase = 0, curWave = 0;
    int lastStep = -1;
};

// LFO 1 target: a continuous Color Band position (0 = Lows, 1 = Low-Mids,
// 2 = Highs) turned into crossfade weights between neighbouring bands, so the
// saturation focus glides instead of jumping.
inline void colorBandWeights(double pos, double* w)
{
    pos = std::clamp(pos, 0.0, 2.0);
    for (int b = 0; b < 3; ++b) w[b] = std::max(0.0, 1.0 - std::abs(pos - b));
}

} // namespace ssb
