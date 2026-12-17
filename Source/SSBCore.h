// SSBCore.h — SSB crystal-filter frequency shifter, DSP core.
// Header-only, no framework dependencies (the JUCE plugin and the offline
// tests both include this file).
//
// Signal chain per channel:
//   x + fb*y[n-1] -> Hilbert (Niemitalo all-pass pair) -> analytic z
//   -> complex crystal-ladder filter (N "crystals": BVD series resonance pole
//      + C0 parallel-resonance notch) -> w
//   -> complex mixer  Re( w * e^{j phi} )   (USB)   or   Re( conj(w) * e^{j phi} ) (LSB)
//      with optional diode-ring saturation -> y
//      QUANTUM: Spurs (spurious crystal modes beside the ladder), Time Crystal
//      (period-doubled phase, i.e. a sub-octave, before the mixer), Zeeman
//      (the carrier split into an anomalous Zeeman multiplet), Mode Hop (loud
//      input jumps the shift to the crystal's 3rd overtone)
//   -> SPIN LIQUID: kagome-lattice network, energy = dry input   (SpinLiquid.h)
//   -> Color (band saturation) -> Compressor -> Auto-wah        (ToneStages.h)
//      LFO 1 -> Color Band position, LFO 2 -> Wah amount        (Modulation.h)
//   -> [NUKE: 1176 "all buttons in" style FET compressor, stereo-linked]
//   -> dry/wet mix -> output gain -> LOW CUT (independent, very last)
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

#include "Modulation.h"
#include "ToneStages.h"
#include "SpinLiquid.h"
#include <kobdsp/CutFilter.h>

namespace ssb
{
using cd = std::complex<double>;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr int kMaxPoles = 8;

//==============================================================================
// 90-degree phase splitter: two chains of 4 second-order all-passes
// (Olli Niemitalo's coefficients; the table lists a, each stage uses a^2). Usable from ~20 Hz to fs/2 - 20 Hz at
// 44.1 kHz with < 0.7 deg phase error. No latency, just phase rotation.
class HilbertPair
{
public:
    void reset()
    {
        for (auto& s : a) s = {};
        for (auto& s : b) s = {};
        delayedA = 0.0;
    }

    // Returns the analytic signal: real ~ x (phase-shifted), imag = +90 deg.
    cd process(double x)
    {
        double ya = x, yb = x;
        for (int i = 0; i < 4; ++i) ya = a[i].tick(ya, kA[i] * kA[i]);
        for (int i = 0; i < 4; ++i) yb = b[i].tick(yb, kB[i] * kB[i]);
        const double re = delayedA; // one-sample delay on the A chain
        delayedA = ya;
        return { re, -yb };         // B lags A by 90 deg -> -B is the +90 quadrature
    }

private:
    struct AP
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        double tick(double x, double c)
        {
            const double y = c * (x + y2) - x2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }
    };
    static constexpr double kA[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
    static constexpr double kB[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
    std::array<AP, 4> a {}, b {};
    double delayedA = 0.0;
};

//==============================================================================
// Crystal ladder filter design, entirely in the complex domain.
//
// Each crystal k contributes one complex section:
//   H_k(z) = g_k * (1 + q z^-1)/(1 - p_k z^-1)           motional L1-C1-R1 (series resonance)
//               * (1 - n_k z^-1)/(1 - r n_k z^-1)        C0 (parallel resonance, notch above)
//
// The p_k come from a Butterworth / Chebyshev-I low-pass prototype with cutoff
// = bandwidth/2 (bilinear, pre-warped; its zero at z=-1 rotates to q=e^{j w0},
// i.e. a zero at the mirror point fc - fs/2), then rotated by e^{j w0} to the
// passband centre. Rotating (instead of the usual LP->BP transform) keeps the
// filter one-sided: it passes +f and rejects -f, like a real SSB filter. The
// notches only exist on the upper side, which produces the steep, lopsided
// upper skirt of a lower-sideband ladder filter.
struct FilterSpec
{
    double bandwidthHz = 2400.0; // 250 (CW) .. 20000 (hi-fi)
    double ifShiftHz = 0.0;      // moves the passband centre
    int poles = 6;               // 4..8 crystals
    double rippleDb = 0.5;       // 0 = Butterworth
};

struct FilterDesign
{
    int n = 0;
    double loHz = 0, hiHz = 0, centreHz = 0;
    std::array<cd, kMaxPoles> p {};     // resonator poles
    std::array<cd, kMaxPoles> nz {};    // notch zeros (on the unit circle)
    std::array<cd, kMaxPoles> np {};    // notch poles (r * nz)
    std::array<bool, kMaxPoles> hasNotch {};
    std::array<double, kMaxPoles> g {}; // per-section gain normalisation
    cd q { 1.0, 0.0 };                  // rotated bilinear zero term

    // Spurious modes: narrow one-sided resonances above the passband (unwanted
    // anharmonic modes of a real crystal). Unity gain at their peak, scaled by
    // spurLevel and the Spurs control. Only used when Spurs > 0.
    static constexpr int kSpurs = 3;
    std::array<cd, kSpurs> spurP {};
    std::array<double, kSpurs> spurG {}, spurLevel {}, spurHz {};
    std::array<bool, kSpurs> spurOn {};

    // Ladder plus spurs at `amount` (0..1), for the display.
    cd responseWithSpurs(double fHz, double fs, double amount) const
    {
        cd h = response(fHz, fs);
        if (amount <= 0.0) return h;
        const cd zi = std::polar(1.0, -kTwoPi * fHz / fs);
        for (int k = 0; k < kSpurs; ++k)
            if (spurOn[(size_t) k]) h += amount * spurLevel[(size_t) k] * spurG[(size_t) k] / (1.0 - spurP[(size_t) k] * zi);
        return h;
    }

    // Complex frequency response at f Hz (f may be negative).
    cd response(double fHz, double fs) const
    {
        const cd zi = std::polar(1.0, -kTwoPi * fHz / fs); // z^-1
        cd h { 1.0, 0.0 };
        for (int k = 0; k < n; ++k)
        {
            cd s = g[k] * (1.0 + q * zi) / (1.0 - p[k] * zi);
            if (hasNotch[k]) s *= (1.0 - nz[k] * zi) / (1.0 - np[k] * zi);
            h *= s;
        }
        return h;
    }
};

// Where the passband sits for a given bandwidth (SSB rig-style):
//  - voice widths: 300 Hz low edge
//  - wide (hi-fi): low edge slides down towards ~30 Hz
//  - CW widths: centred on a 700 Hz "CW pitch"
inline void passbandFor(double bw, double ifShift, double fs, double& lo, double& hi, double& centre)
{
    double loAuto = bw <= 3000.0 ? 300.0 : 300.0 * std::pow(3000.0 / bw, 1.2);
    centre = std::max(700.0, loAuto + 0.5 * bw) + ifShift;
    const double maxHi = 0.45 * fs;
    centre = std::clamp(centre, 0.5 * bw + 10.0, std::max(0.5 * bw + 10.0, maxHi - 0.5 * bw));
    lo = centre - 0.5 * bw;
    hi = centre + 0.5 * bw;
}

inline FilterDesign designCrystalFilter(const FilterSpec& spec, double fs)
{
    FilterDesign d;
    d.n = std::clamp(spec.poles, 1, kMaxPoles);
    const double bw = std::clamp(spec.bandwidthHz, 50.0, 0.45 * fs);
    passbandFor(bw, spec.ifShiftHz, fs, d.loHz, d.hiHz, d.centreHz);

    const int N = d.n;
    const double halfBw = std::min(0.5 * bw, 0.24 * fs);
    const double wc = 2.0 * fs * std::tan(kPi * halfBw / fs); // pre-warped analog cutoff
    const cd rot = std::polar(1.0, kTwoPi * d.centreHz / fs);
    d.q = rot;

    const bool cheby = spec.rippleDb > 1.0e-3;
    double sh = 1.0, ch = 1.0;
    if (cheby)
    {
        const double eps = std::sqrt(std::pow(10.0, spec.rippleDb / 10.0) - 1.0);
        const double mu = std::asinh(1.0 / eps) / N;
        sh = std::sinh(mu);
        ch = std::cosh(mu);
    }

    for (int k = 0; k < N; ++k)
    {
        const double th = kPi * (2.0 * k + 1.0) / (2.0 * N);
        const cd pa = wc * cd(-sh * std::sin(th), ch * std::cos(th)); // analog LP prototype pole
        const cd pz = (1.0 + pa / (2.0 * fs)) / (1.0 - pa / (2.0 * fs)); // bilinear
        d.p[k] = pz * rot;
    }

    // Butterworth-Van Dyke notches: the parallel resonance (C0) of each crystal
    // sits a little above its series resonance. Stagger them across the upper
    // skirt; each notch is a zero on the unit circle with a pole just inside it.
    for (int k = 0; k < N; ++k)
    {
        const double frac = N > 1 ? double(k) / (N - 1) : 0.0;
        const double fn = d.hiHz + bw * (0.10 + 0.55 * frac * frac) + 15.0;
        const double notchWidth = std::max(8.0, bw * (0.06 + 0.08 * frac)); // Hz
        d.hasNotch[k] = fn < 0.48 * fs;
        if (d.hasNotch[k])
        {
            d.nz[k] = std::polar(1.0, kTwoPi * fn / fs);
            d.np[k] = d.nz[k] * std::exp(-kPi * notchWidth / fs);
        }
    }

    // Normalise each section to unity at the centre, then fix the overall peak.
    const cd zc = std::polar(1.0, -kTwoPi * d.centreHz / fs);
    for (int k = 0; k < N; ++k)
    {
        cd s = (1.0 + d.q * zc) / (1.0 - d.p[k] * zc);
        if (d.hasNotch[k]) s *= (1.0 - d.nz[k] * zc) / (1.0 - d.np[k] * zc);
        d.g[k] = 1.0 / std::abs(s);
    }
    // Ripple trough at centre (even-order Chebyshev) and notch tilt: measure the
    // real passband peak and normalise it to 0 dB so feedback stays bounded.
    double peak = 0.0;
    for (int i = 0; i <= 64; ++i)
    {
        const double f = d.loHz + (d.hiHz - d.loHz) * i / 64.0;
        peak = std::max(peak, std::abs(d.response(f, fs)));
    }
    if (peak > 0.0)
    {
        const double corr = std::pow(1.0 / peak, 1.0 / N);
        for (int k = 0; k < N; ++k) d.g[k] *= corr;
    }

    // Spurious modes: real AT-cut crystals have weaker anharmonic modes a little above
    // the main resonance. Three narrow (6 Hz) resonances at inharmonic offsets.
    static constexpr double kSpurOffset[FilterDesign::kSpurs] = { 0.21, 0.47, 0.83 };
    static constexpr double kSpurLevel[FilterDesign::kSpurs] = { 0.5, 0.35, 0.25 };
    const double rs = std::exp(-kPi * 6.0 / fs);
    for (int k = 0; k < FilterDesign::kSpurs; ++k)
    {
        const double f = d.hiHz + 40.0 + bw * kSpurOffset[k];
        d.spurHz[(size_t) k] = f;
        d.spurOn[(size_t) k] = f < 0.45 * fs;
        d.spurP[(size_t) k] = std::polar(rs, kTwoPi * f / fs);
        d.spurG[(size_t) k] = 1.0 - rs;
        d.spurLevel[(size_t) k] = kSpurLevel[k];
    }
    return d;
}

//==============================================================================
struct Params
{
    double detuneHz = 0.0;   // +-1000
    double spreadHz = 0.0;   // L gets -spread, R gets +spread
    double bandwidthHz = 2400.0;
    double ifShiftHz = 0.0;
    int poles = 6;
    double rippleDb = 0.5;
    int sideband = 0;        // 0 = USB, 1 = LSB
    double driveDb = 0.0;    // 0..30
    double feedback = 0.0;   // -0.95..0.95
    double mix = 1.0;        // 0..1
    double outputDb = 0.0;
    bool nuke = false;       // 1176 "all buttons in" mode on the wet signal
    double colorAmount = 0.0; // 0..1 band saturation
    int colorBand = 0;        // Color::Band
    double compAmount = 0.0;  // 0..1 (0 = off)
    int compRatio = 1;        // index into Compressor::kRatios (2, 4, 8, 20)
    double wahDepth = 0.0;    // 0..1 (0 = off)
    double wahRateHz = 1.5;   // rocking-foot LFO rate
    std::array<LfoSettings, 2> lfo {}; // each has its own target (default Off)
    bool lowCutOn = false;
    double lowCutHz = 0.0;    // 0..1000
    bool hiCutOn = false;
    double hiCutHz = 20000.0; // 500..20000 (20 kHz = no cut)
    // Spin liquid (herbertsmithite's kagome lattice); liquid 0 = off
    double liquid = 0.0;       // 0..1
    double gapDb = -30.0;      // -60..0
    double exchangeHz = 2.0;   // J: 0.5..40
    double latticeHz = 110.0;  // 30..1000
    double coherenceS = 1.5;   // 0.1..10
    double temperatureK = 0.0; // 0..40 K: thermal spinon / vison pairs
    double visonHopHz = 0.0;   // 0..8: how often visons move
    int visons = 0;            // vison pattern (KagomeLattice::visonTargets)
    int sector = 0;            // topological sector (flux through the torus's holes)
    int defects = 0;           // Zn-hole pattern (KagomeLattice::defectSites)
    // Quantum row; every one is off at 0 (bit-identical to not having it)
    double spurs = 0.0;        // 0..1 spurious crystal modes
    double modeHop = 0.0;      // 0..1 sensitivity: loud input jumps the shift to x3
    double fieldHz = 0.0;      // 0..400 Zeeman splitting (sigma-line spacing)
    double timeCrystal = 0.0;  // 0..1 period-doubled (sub-octave) blend
    double melt = 0.0;         // 0..1 how often the time crystal slips phase
};

//==============================================================================
// "Nuke": the 1176 all-buttons-in trick. Pressing every ratio button shifts the
// FET bias so the gain computer over-compresses (output *drops* as input rises
// past threshold), attack lags just enough to let a crack of transient through,
// release pumps, and the output stage distorts. Here it sits on the wet signal
// after the feedback tap, so it can't push the feedback loop into self-oscillation;
// what it does is drag the crystal ringing and the barberpole tails right up front.
class Nuke
{
public:
    void prepare(double fs)
    {
        atk = 1.0 - std::exp(-1.0 / (0.0008 * fs));      // ~0.8 ms: lets a click of transient through
        relFast = 1.0 - std::exp(-1.0 / (0.060 * fs));   // pumping
        relSlow = 1.0 - std::exp(-1.0 / (0.250 * fs));   // programme-dependent hold-down
        grSmooth = 1.0 - std::exp(-1.0 / (0.0003 * fs));
        reset();
    }
    void reset() { envFast = envSlow = 0.0; grDb = 0.0; }

    // Linked detector: feed the peak across channels, get a gain to apply to all.
    double gainFor(double peak)
    {
        envFast += (peak > envFast ? atk : relFast) * (peak - envFast);
        envSlow += (peak > envSlow ? atk * 0.1 : relSlow) * (peak - envSlow);
        const double env = std::max(envFast, 0.5 * envSlow);
        const double levelDb = 20.0 * std::log10(env + 1e-9);
        const double over = levelDb - kThresholdDb;
        // soft knee, then a slope beyond limiting (ratio "more than infinite")
        double target = 0.0;
        if (over > kKneeDb) target = over * kSlope;
        else if (over > -kKneeDb) target = kSlope * (over + kKneeDb) * (over + kKneeDb) / (4.0 * kKneeDb);
        target = std::min(target, kMaxGrDb);
        grDb += grSmooth * (target - grDb);
        return std::pow(10.0, (kMakeupDb - grDb) / 20.0);
    }

    // FET output stage: asymmetric soft clip, unity slope at 0.
    static double saturate(double x)
    {
        constexpr double b = 0.18, k = 1.25;
        const double tb = std::tanh(b);
        return (std::tanh(k * x + b) - tb) / (k * (1.0 - tb * tb));
    }

    double gainReductionDb() const { return grDb; }

private:
    static constexpr double kThresholdDb = -30.0;
    static constexpr double kKneeDb = 3.0;
    static constexpr double kSlope = 1.12;   // >1: over-compression
    static constexpr double kMaxGrDb = 40.0;
    static constexpr double kMakeupDb = 20.0;
    double atk = 0.1, relFast = 0.001, relSlow = 0.0001, grSmooth = 0.1;
    double envFast = 0, envSlow = 0, grDb = 0;
};

class Engine
{
public:
    void prepare(double sampleRate, int numChannels)
    {
        fs = sampleRate;
        chans.assign((size_t) std::max(1, numChannels), Channel {});
        // ~20 ms smoothing for audio-rate params, ~40 ms for filter geometry
        smoothCoef = 1.0 - std::exp(-1.0 / (0.020 * fs));
        geomCoef = 1.0 - std::exp(-(double) kCoefInterval / (0.040 * fs));
        nukeStage.prepare(fs);
        color.prepare(fs, (int) chans.size());
        comp.prepare(fs);
        wah.prepare(fs, (int) chans.size());
        lowCut.prepare(fs, (int) chans.size());
        hiCut.prepare(fs, (int) chans.size());
        spin.prepare(fs);
        hopAtk = 1.0 - std::exp(-1.0 / (0.001 * fs));
        hopRel = 1.0 - std::exp(-1.0 / (0.060 * fs));
        hopUp = 1.0 - std::exp(-1.0 / (0.003 * fs));
        hopDown = 1.0 - std::exp(-1.0 / (0.040 * fs));
        slipStep = 1.0 / (0.003 * fs);
        lfos[0].prepare(fs, 0x1234567u);
        lfos[1].prepare(fs, 0x7654321u);
        snapToTargets();
        reset();
    }

    void reset()
    {
        for (auto& c : chans)
        {
            c.hil.reset();
            c.xPrev.fill({});
            c.s1.fill({});
            c.v1.fill({});
            c.uPrev.fill({});
            c.phaseU = c.phaseL = 0.0;
            c.fbPrev = 0.0;
            c.spurY.fill({});
            c.tcTheta = 0.0; c.tcPrev = {}; c.tcGain = 1.0; c.tcDir = 0;
        }
        counter = 0;
        hopEnv = hopH = 0.0; hopped = false;
        zeePsi = 0.0;
        rng = 0x2545F491u;
        nukeStage.reset();
        color.reset();
        comp.reset();
        wah.reset();
        spin.reset();
        for (auto& l : lfos) l.reset();
        modOut = {};
        lowCut.reset(target.lowCutOn, target.lowCutHz);
        hiCut.reset(target.hiCutOn, target.hiCutHz);
    }

    // Host transport, once per block. ppqAtStart < 0 when stopped / unknown.
    void setTransport(double bpm, double ppqAtStart, bool playing)
    {
        hostBpm = bpm > 0.0 ? bpm : 120.0;
        hostPpq = playing ? ppqAtStart : -1.0;
    }

    // Thread-safe: the UI's Retrigger buttons call this.
    void retriggerLfo(int i) { if (i >= 0 && i < 2) retrigFlag[(size_t) i].store(true); }

    // For the UI: latest LFO phase (0..1) and output (-1..1).
    float lfoPhase(int i) const { return uiPhase[(size_t) i].load(); }
    float lfoValue(int i) const { return uiValue[(size_t) i].load(); }

    void setParams(const Params& p) { target = p; }

    const FilterDesign& currentDesign() const { return des; }
    double nukeGainReductionDb() const { return nukeStage.gainReductionDb(); }
    const SpinLiquid& spinLiquid() const { return spin; }

    // In-place processing of non-interleaved buffers.
    void process(float* const* io, int numChannels, int numSamples)
    {
        numChannels = std::min<int>({ numChannels, (int) chans.size(), kMaxChannels });
        std::array<double, kMaxChannels> dryS {}, wetS {};
        for (int i = 0; i < numSamples; ++i)
        {
            if (counter-- <= 0)
            {
                counter = kCoefInterval - 1;
                updateGeometry();
            }
            tickSmoothers();

            // LFOs (one per sample, shared by all channels). Either one can
            // modulate the other's Rate / Depth (using its previous output).
            const double ppqNow = hostPpq >= 0.0 ? hostPpq + i * hostBpm / 60.0 / fs : -1.0;
            for (int l = 0; l < 2; ++l)
            {
                if (retrigFlag[(size_t) l].exchange(false)) lfos[(size_t) l].retrigger();
                LfoSettings s = target.lfo[(size_t) l];
                const int other = 1 - l;
                const double mr = target.lfo[(size_t) other].target == (int) ModTarget::OtherLfoRate ? modOut[(size_t) other] : 0.0;
                const double md = target.lfo[(size_t) other].target == (int) ModTarget::OtherLfoDepth ? modOut[(size_t) other] : 0.0;
                if (mr != 0.0)
                {
                    if (s.sync) s.syncIndex = std::clamp((int) std::lround(s.syncIndex + mr * (kNumSyncDivisions - 1)), 0, kNumSyncDivisions - 1);
                    else s.rateHz = kRangeLfoRate.apply(s.rateHz, mr);
                }
                if (md != 0.0) s.depth = std::clamp(s.depth + md, 0.0, 1.0);
                // A switched-off LFO keeps running (so switching on doesn't jump) but modulates nothing.
                const double out = lfos[(size_t) l].tick(s, hostBpm, ppqNow);
                modOut[(size_t) l] = s.on ? out : 0.0;
            }

            // Every control, with any LFO modulation added in knob space.
            const double detuneHz  = modded(ModTarget::Detune, kRangeDetune, cur.detuneHz);
            const double spreadHz  = modded(ModTarget::Spread, kRangeSpread, cur.spreadHz);
            const double sideband  = modded(ModTarget::Sideband, kRangeUnit, cur.sideband);
            const double driveDb   = modded(ModTarget::Drive, kRangeDrive, cur.driveDb);
            const double feedback  = modded(ModTarget::Feedback, kRangeFeedback, cur.feedback);
            const double colorAmt  = modded(ModTarget::Color, kRangeUnit, cur.colorAmount);
            const double bandPos   = modded(ModTarget::ColorBand, kRangeBand, cur.colorBandPos);
            const double compAmt   = modded(ModTarget::Comp, kRangeUnit, cur.compAmount);
            const double ratioPos  = modded(ModTarget::Ratio, kRangeRatio, (double) std::clamp(target.compRatio, 0, 3));
            const double nukeAmt   = modded(ModTarget::Nuke, kRangeUnit, cur.nuke);
            const double wahAmt    = modded(ModTarget::Wah, kRangeUnit, cur.wahDepth);
            const double wahRate   = modded(ModTarget::WahRate, kRangeWahRate, target.wahRateHz);
            const double mixAmt    = modded(ModTarget::Mix, kRangeUnit, cur.mix);
            const double outputDb  = modded(ModTarget::Output, kRangeOutput, cur.outputDb);
            const bool lowCutOn    = modded(ModTarget::LowCut, kRangeUnit, target.lowCutOn ? 1.0 : 0.0) >= 0.5;
            const double lowCutHz  = modded(ModTarget::LowCutFreq, kRangeLowCut, target.lowCutHz);
            const bool hiCutOn     = modded(ModTarget::HiCut, kRangeUnit, target.hiCutOn ? 1.0 : 0.0) >= 0.5;
            const double hiCutHz   = modded(ModTarget::HiCutFreq, kRangeHiCut, target.hiCutHz);
            const double liquidAmt = modded(ModTarget::Liquid, kRangeUnit, cur.liquid);
            const double spursAmt  = modded(ModTarget::Spurs, kRangeUnit, cur.spurs);
            const double hopAmt    = modded(ModTarget::ModeHop, kRangeUnit, target.modeHop);
            const double fieldHz   = modded(ModTarget::Field, kRangeField, cur.fieldHz);
            const double tcAmt     = modded(ModTarget::TimeCrystal, kRangeUnit, cur.timeCrystal);
            const double meltAmt   = modded(ModTarget::Melt, kRangeUnit, target.melt);
            colorBandWeights(bandPos, cur.colorW.data());
            // Ratio glides between the 2/4/8/20 steps when modulated (no gain jumps)
            const int ri = std::min((int) ratioPos, 2);
            const double ratio = Compressor::kRatios[ri] + (ratioPos - ri) * (Compressor::kRatios[ri + 1] - Compressor::kRatios[ri]);

            const double g = std::pow(10.0, driveDb / 20.0);
            const bool driven = driveDb > 0.01;
            const double driveNorm = driveDb / 30.0;
            const double bias = 0.25 * driveNorm;               // diode mismatch -> even harmonics
            const double tb = std::tanh(bias);
            const double slope = g * (1.0 - tb * tb);
            const double makeup = std::sqrt(g);
            const double loK = 3.0 * driveNorm;                 // LO squaring under overdrive
            const double loNorm = loK > 1e-3 ? 1.0 / std::tanh(loK) : 1.0;
            const double outGain = std::pow(10.0, outputDb / 20.0);
            const double fCarrierL = des.loHz + des.hiHz;       // LSB: invert band onto itself

            // Mode hop: a crystal driven hard jumps to its 3rd overtone, so the shift
            // triples while the input is loud (with hysteresis), then falls back.
            {
                double pk = 0.0;
                for (int c = 0; c < numChannels; ++c) pk = std::max(pk, (double) std::abs(io[c][i]));
                hopEnv += (pk > hopEnv ? hopAtk : hopRel) * (pk - hopEnv);
                if (hopAmt > 1e-6)
                {
                    const double thr = -6.0 - 36.0 * hopAmt, lvl = 20.0 * std::log10(hopEnv + 1e-9);
                    if (lvl > thr) hopped = true;
                    else if (lvl < thr - 6.0) hopped = false;
                }
                else hopped = false;
                const double ht = hopped ? 1.0 : 0.0;
                hopH += (ht > hopH ? hopUp : hopDown) * (ht - hopH);
                if (! hopped && hopH < 1e-7) hopH = 0.0;
            }
            const double hopMul = 1.0 + 2.0 * hopH;

            // Zeeman: the carrier splits into the anomalous Zeeman pattern of the sodium D2
            // line: pi lines at +-1/3 (weight 2 each) and sigma lines at +-1, +-5/3 (weights 1, 3)
            // in units of the Field. Sigma+ and sigma- are circularly polarised opposite ways,
            // so L hears the pi lines + sigma+, R the pi lines + sigma-.
            const double zeeAmt = std::min(1.0, fieldHz / 2.0);
            std::array<cd, 3> zee { cd(1.0), cd(1.0), cd(1.0) }; // L, R, mono
            const bool zeeOn = zeeAmt > 1e-9;
            if (zeeOn)
            {
                zeePsi = wrap(zeePsi + kTwoPi * fieldHz / 3.0 / fs);
                const double pi = 4.0 * std::cos(zeePsi);
                const cd sp = std::polar(1.0, 3.0 * zeePsi) + 3.0 * std::polar(1.0, 5.0 * zeePsi);
                zee[0] = 1.0 + zeeAmt * ((pi + sp) / 8.0 - 1.0);
                zee[1] = 1.0 + zeeAmt * ((pi + std::conj(sp)) / 8.0 - 1.0);
                zee[2] = 1.0 + zeeAmt * ((pi + 2.0 * sp.real()) / 12.0 - 1.0);
            }
            else zeePsi = 0.0;

            for (int c = 0; c < numChannels; ++c)
            {
                Channel& ch = chans[(size_t) c];
                const double dry = io[c][i];
                const double spread = numChannels > 1 ? (c == 0 ? -spreadHz : spreadHz) : 0.0;
                const double fU = hopMul * (detuneHz + spread);
                const double fL = fCarrierL + hopMul * (detuneHz + spread);

                // 1. feedback + Hilbert
                const double in = dry + feedback * ch.fbPrev;
                const cd z = ch.hil.process(in);
                cd w = z;

                // 2. crystal ladder
                for (int k = 0; k < des.n; ++k)
                {
                    const cd u = des.g[k] * (w + des.q * ch.xPrev[(size_t) k]) + des.p[k] * ch.s1[(size_t) k];
                    ch.xPrev[(size_t) k] = w;
                    ch.s1[(size_t) k] = u;
                    if (des.hasNotch[(size_t) k])
                    {
                        const cd v = u - des.nz[(size_t) k] * ch.uPrev[(size_t) k] + des.np[(size_t) k] * ch.v1[(size_t) k];
                        ch.uPrev[(size_t) k] = u;
                        ch.v1[(size_t) k] = v;
                        w = v;
                    }
                    else
                    {
                        w = u;
                    }
                }

                // 2b. spurious modes, fed from the ladder's input
                if (spursAmt > 1e-6)
                {
                    cd sp {};
                    for (int k = 0; k < FilterDesign::kSpurs; ++k)
                        if (des.spurOn[(size_t) k])
                        {
                            ch.spurY[(size_t) k] = des.spurG[(size_t) k] * z + des.spurP[(size_t) k] * ch.spurY[(size_t) k];
                            sp += des.spurLevel[(size_t) k] * ch.spurY[(size_t) k];
                        }
                    w += spursAmt * sp;
                }
                else ch.spurY.fill({});

                // 2c. time crystal: halve the analytic phase (period doubling). Theta/2 and
                //     Theta/2 + pi are the two degenerate states; Melt makes it slip between them.
                if (std::abs(w) > 1e-12)
                {
                    if (std::abs(ch.tcPrev) > 1e-12) ch.tcTheta += std::arg(w * std::conj(ch.tcPrev));
                    else ch.tcTheta = std::arg(w);
                    if (ch.tcTheta >= 2.0 * kTwoPi) ch.tcTheta -= 2.0 * kTwoPi;
                    else if (ch.tcTheta < -2.0 * kTwoPi) ch.tcTheta += 2.0 * kTwoPi;
                }
                ch.tcPrev = w;
                if (tcAmt > 1e-6)
                {
                    if (ch.tcDir == 0 && meltAmt > 1e-6 && nextRand() < meltAmt * meltAmt * 12.0 / fs) ch.tcDir = -1;
                    if (ch.tcDir < 0 && (ch.tcGain -= slipStep) <= 0.0) { ch.tcGain = 0.0; ch.tcTheta += kTwoPi; ch.tcDir = 1; }
                    else if (ch.tcDir > 0 && (ch.tcGain += slipStep) >= 1.0) { ch.tcGain = 1.0; ch.tcDir = 0; }
                    const cd sub = std::polar(std::abs(w) * ch.tcGain, 0.5 * ch.tcTheta);
                    w += tcAmt * (sub - w);
                }

                // 4. mixer drive (diode-ring style saturation of each port)
                double I = w.real(), Q = w.imag();
                if (driven)
                {
                    I = (std::tanh(g * I + bias) - tb) / slope * makeup;
                    Q = (std::tanh(g * Q + bias) - tb) / slope * makeup;
                }
                double IL = I, QL = Q;
                if (zeeOn)
                {   // USB: Re(w Z e^{j phi});  LSB: Re(conj(w) Z e^{j phi}) = Re(conj(w conj(Z)) e^{j phi})
                    const cd Z = zee[numChannels == 1 ? (size_t) 2 : (size_t) std::min(c, 1)];
                    const cd wu = cd(I, Q) * Z, wl = cd(I, Q) * std::conj(Z);
                    I = wu.real(); Q = wu.imag(); IL = wl.real(); QL = wl.imag();
                }

                // 3. complex oscillator: Re(w e^{j phi}) or Re(conj(w) e^{j phi})
                ch.phaseU = wrap(ch.phaseU + kTwoPi * fU / fs);
                ch.phaseL = wrap(ch.phaseL + kTwoPi * fL / fs);
                const double yU = lo(std::cos(ch.phaseU), loK, loNorm) * I - lo(std::sin(ch.phaseU), loK, loNorm) * Q;
                const double yL = lo(std::cos(ch.phaseL), loK, loNorm) * IL + lo(std::sin(ch.phaseL), loK, loNorm) * QL;
                double wet = yU + sideband * (yL - yU); // sideband is smoothed 0..1

                // 5. feedback tap (without makeup so loop gain stays <= |fb|),
                //    soft-limited so the loop can never run away.
                if (! std::isfinite(wet)) { wet = 0.0; resetChannel(ch); }
                const double tap = driven ? wet / makeup : wet;
                ch.fbPrev = 1.5 * std::tanh(tap / 1.5);

                dryS[(size_t) c] = dry;
                wetS[(size_t) c] = wet;
            }

            // 5b. Spin liquid: the crystal's output runs through the kagome lattice; the
            //     dry input's energy breaks singlets. Fully skipped at 0 (bit-identical).
            if (liquidAmt > 1e-5)
            {
                SpinLiquid::Settings ss;
                ss.gapDb = modded(ModTarget::Gap, kRangeGap, target.gapDb);
                ss.exchangeHz = modded(ModTarget::Exchange, kRangeExchange, target.exchangeHz);
                ss.latticeHz = modded(ModTarget::Lattice, kRangeLattice, target.latticeHz);
                ss.coherenceS = modded(ModTarget::Coherence, kRangeCoherence, target.coherenceS);
                ss.temperatureK = modded(ModTarget::Temperature, kRangeTemperature, target.temperatureK);
                ss.visonHopHz = modded(ModTarget::VisonHop, kRangeVisonHop, target.visonHopHz);
                ss.visons = target.visons;
                ss.sector = target.sector;
                ss.defects = target.defects;
                double in = 0.0, energy = 0.0;
                for (int c = 0; c < numChannels; ++c)
                {
                    in += wetS[(size_t) c];
                    energy = std::max(energy, std::abs(dryS[(size_t) c]));
                }
                in /= std::max(1, numChannels);
                const auto [sl, sr] = spin.process(in, energy, ss);
                for (int c = 0; c < numChannels; ++c)
                {
                    const double lat = numChannels == 1 ? 0.5 * (sl + sr) : (c == 0 ? sl : sr);
                    wetS[(size_t) c] += liquidAmt * (lat - wetS[(size_t) c]);
                }
            }

            // 6. Color: band-focused analog saturation
            for (int c = 0; c < numChannels; ++c)
                wetS[(size_t) c] = color.process(c, wetS[(size_t) c], colorAmt, cur.colorW.data());

            // 7. Compressor (stereo-linked); amount 0 = bypass
            {
                double pk = 0.0;
                for (int c = 0; c < numChannels; ++c) pk = std::max(pk, std::abs(wetS[(size_t) c]));
                const double cg = comp.gainFor(pk, compAmt, ratio);
                const double engage = std::min(1.0, compAmt * 20.0);
                if (engage > 1e-5)
                    for (int c = 0; c < numChannels; ++c) wetS[(size_t) c] *= 1.0 + engage * (cg - 1.0);
            }

            // 8. Auto-wah (runs always so engaging it doesn't click)
            {
                double pk = 0.0;
                for (int c = 0; c < numChannels; ++c) pk = std::max(pk, std::abs(wetS[(size_t) c]));
                wah.tick(pk, wahRate);
                for (int c = 0; c < numChannels; ++c)
                {
                    const double wv = wah.process(c, wetS[(size_t) c]);
                    wetS[(size_t) c] += wahAmt * (wv - wetS[(size_t) c]);
                }
            }

            // 9. Nuke (stereo-linked), crossfaded in/out
            double peak = 0.0;
            for (int c = 0; c < numChannels; ++c) peak = std::max(peak, std::abs(wetS[(size_t) c]));
            const double ng = nukeStage.gainFor(peak);
            if (nukeAmt > 1e-4)
                for (int c = 0; c < numChannels; ++c)
                {
                    const double n = Nuke::saturate(wetS[(size_t) c] * ng);
                    wetS[(size_t) c] += nukeAmt * (n - wetS[(size_t) c]);
                }

            // 10. Output low cut: independent of everything above, applied last.
            lowCut.tick(lowCutOn, lowCutHz);
            hiCut.tick(hiCutOn, hiCutHz);
            for (int c = 0; c < numChannels; ++c)
            {
                const double dry = dryS[(size_t) c];
                const double out = (dry + mixAmt * (wetS[(size_t) c] - dry)) * outGain;
                io[c][i] = (float) hiCut.process(c, lowCut.process(c, out));
            }
        }
        spin.publish();
        for (size_t l = 0; l < 2; ++l)
        {
            uiPhase[l].store((float) lfos[l].phase());
            uiValue[l].store((float) lfos[l].value());
        }
    }

private:
    static constexpr int kCoefInterval = 16;
    static constexpr int kMaxChannels = 8;

    struct Channel
    {
        HilbertPair hil;
        std::array<cd, kMaxPoles> xPrev {}, s1 {}, uPrev {}, v1 {};
        double phaseU = 0, phaseL = 0, fbPrev = 0;
        std::array<cd, FilterDesign::kSpurs> spurY {};
        double tcTheta = 0, tcGain = 1; cd tcPrev {}; int tcDir = 0; // time crystal
    };
    struct Smoothed
    {
        double detuneHz, spreadHz, logBw, ifShiftHz, rippleDb, sideband, driveDb, feedback, mix, outputDb, nuke;
        double colorAmount, compAmount, wahDepth, colorBandPos, liquid, spurs, fieldHz, timeCrystal;
        std::array<double, 3> colorW;
        int poles;
    };

    static double wrap(double ph) { return ph >= kPi ? ph - kTwoPi : (ph < -kPi ? ph + kTwoPi : ph); }
    static double lo(double v, double k, double norm) { return k > 1e-3 ? std::tanh(k * v) * norm : v; }

    void resetChannel(Channel& ch)
    {
        ch.hil.reset();
        ch.xPrev.fill({}); ch.s1.fill({}); ch.uPrev.fill({}); ch.v1.fill({});
        ch.fbPrev = 0;
        ch.spurY.fill({}); ch.tcTheta = 0; ch.tcPrev = {}; ch.tcGain = 1; ch.tcDir = 0;
    }

    void snapToTargets()
    {
        cur.detuneHz = target.detuneHz;
        cur.spreadHz = target.spreadHz;
        cur.logBw = std::log(target.bandwidthHz);
        cur.ifShiftHz = target.ifShiftHz;
        cur.rippleDb = target.rippleDb;
        cur.sideband = target.sideband;
        cur.driveDb = target.driveDb;
        cur.feedback = target.feedback;
        cur.mix = target.mix;
        cur.outputDb = target.outputDb;
        cur.nuke = target.nuke ? 1.0 : 0.0;
        cur.colorAmount = target.colorAmount;
        cur.compAmount = target.compAmount;
        cur.wahDepth = target.wahDepth;
        cur.colorBandPos = target.colorBand;
        cur.liquid = target.liquid;
        cur.spurs = target.spurs;
        cur.fieldHz = target.fieldHz;
        cur.timeCrystal = target.timeCrystal;
        colorBandWeights(cur.colorBandPos, cur.colorW.data());
        cur.poles = target.poles;
        designNow();
    }

    void tickSmoothers()
    {
        auto sm = [this](double& v, double t) { v += smoothCoef * (t - v); };
        sm(cur.detuneHz, target.detuneHz);
        sm(cur.spreadHz, target.spreadHz);
        sm(cur.sideband, (double) target.sideband);
        sm(cur.driveDb, target.driveDb);
        sm(cur.feedback, target.feedback);
        sm(cur.mix, target.mix);
        sm(cur.outputDb, target.outputDb);
        sm(cur.nuke, target.nuke ? 1.0 : 0.0);
        sm(cur.colorAmount, target.colorAmount);
        sm(cur.compAmount, target.compAmount);
        sm(cur.wahDepth, target.wahDepth);
        sm(cur.colorBandPos, (double) target.colorBand);
        sm(cur.liquid, target.liquid);
        sm(cur.spurs, target.spurs);
        sm(cur.fieldHz, target.fieldHz);
        sm(cur.timeCrystal, target.timeCrystal);
        // land exactly on 0 so "off" is bit-identical
        for (auto [v, t] : { std::pair { &cur.spurs, target.spurs }, { &cur.fieldHz, target.fieldHz }, { &cur.timeCrystal, target.timeCrystal } })
            if (t == 0.0 && *v < 1e-7) *v = 0.0;
    }

    // Every kCoefInterval samples: glide the filter geometry towards its target,
    // add any LFO modulation, and redesign only if the result changed.
    void updateGeometry()
    {
        const double tBw = std::log(target.bandwidthHz);
        cur.logBw += geomCoef * (tBw - cur.logBw);
        cur.ifShiftHz += geomCoef * (target.ifShiftHz - cur.ifShiftHz);
        cur.rippleDb += geomCoef * (target.rippleDb - cur.rippleDb);
        if (std::abs(tBw - cur.logBw) < 1e-6) cur.logBw = tBw;
        if (std::abs(target.ifShiftHz - cur.ifShiftHz) < 1e-4) cur.ifShiftHz = target.ifShiftHz;
        if (std::abs(target.rippleDb - cur.rippleDb) < 1e-6) cur.rippleDb = target.rippleDb;
        cur.poles = target.poles;

        const FilterSpec s = modulatedSpec();
        if (s.bandwidthHz == designed.bandwidthHz && s.ifShiftHz == designed.ifShiftHz
            && s.rippleDb == designed.rippleDb && s.poles == designed.poles)
            return;
        if (s.poles > designed.poles)
            // newly added sections start from silence
            for (auto& ch : chans)
                for (int k = designed.poles; k < kMaxPoles; ++k)
                {
                    ch.xPrev[(size_t) k] = {}; ch.s1[(size_t) k] = {}; ch.uPrev[(size_t) k] = {}; ch.v1[(size_t) k] = {};
                }
        designed = s;
        des = designCrystalFilter(s, fs);
    }

    FilterSpec modulatedSpec() const
    {
        FilterSpec s;
        s.bandwidthHz = modded(ModTarget::Bandwidth, kRangeBandwidth, std::exp(cur.logBw));
        s.ifShiftHz = modded(ModTarget::IfShift, kRangeIfShift, cur.ifShiftHz);
        s.rippleDb = modded(ModTarget::Ripple, kRangeRipple, cur.rippleDb);
        s.poles = (int) std::lround(modded(ModTarget::Poles, kRangePoles, (double) cur.poles));
        return s;
    }

    void designNow()
    {
        designed = modulatedSpec();
        des = designCrystalFilter(designed, fs);
    }

    // `base` moved by every LFO aimed at `t` (both may target the same control).
    double modded(ModTarget t, const ModRange& range, double base) const
    {
        double m = 0.0;
        for (size_t l = 0; l < 2; ++l)
            if (target.lfo[l].target == (int) t) m += modOut[l];
        return range.apply(base, m);
    }

    // Knob mappings of the modulatable controls (match PluginProcessor's ranges).
    static constexpr ModRange kRangeUnit { ModRange::Lin, 0.0, 1.0 };
    static constexpr ModRange kRangeDetune { ModRange::SymSkew, -1000.0, 1000.0, 0.4 };
    static constexpr ModRange kRangeSpread { ModRange::Skew, 0.0, 50.0, 0.4 };
    static constexpr ModRange kRangeBandwidth { ModRange::Log, 250.0, 20000.0 };
    static constexpr ModRange kRangeIfShift { ModRange::Lin, -1000.0, 1000.0 };
    static constexpr ModRange kRangePoles { ModRange::Lin, 4.0, 8.0 };
    static constexpr ModRange kRangeRipple { ModRange::Lin, 0.0, 3.0 };
    static constexpr ModRange kRangeDrive { ModRange::Lin, 0.0, 30.0 };
    static constexpr ModRange kRangeFeedback { ModRange::Lin, -0.95, 0.95 };
    static constexpr ModRange kRangeBand { ModRange::Lin, 0.0, 2.0 };
    static constexpr ModRange kRangeRatio { ModRange::Lin, 0.0, 3.0 };
    static constexpr ModRange kRangeWahRate { ModRange::Log, 0.1, 8.0 };
    static constexpr ModRange kRangeOutput { ModRange::Lin, -24.0, 12.0 };
    static constexpr ModRange kRangeLowCut { ModRange::Skew, 0.0, 1000.0, 0.45 };
    static constexpr ModRange kRangeHiCut { ModRange::Log, 500.0, 20000.0 };
    static constexpr ModRange kRangeLfoRate { ModRange::Log, 0.01, 40.0 };
    static constexpr ModRange kRangeGap { ModRange::Lin, -60.0, 0.0 };
    static constexpr ModRange kRangeExchange { ModRange::Log, 0.5, 40.0 };
    static constexpr ModRange kRangeLattice { ModRange::Log, 30.0, 1000.0 };
    static constexpr ModRange kRangeCoherence { ModRange::Log, 0.1, 10.0 };
    static constexpr ModRange kRangeTemperature { ModRange::Lin, 0.0, 40.0 };
    static constexpr ModRange kRangeVisonHop { ModRange::Skew, 0.0, 8.0, 0.4 };
    static constexpr ModRange kRangeField { ModRange::Skew, 0.0, 400.0, 0.4 };

    double nextRand() // 0..1, xorshift32 (deterministic per reset)
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (rng >> 8) * (1.0 / 16777216.0);
    }

    double fs = 48000.0;
    double smoothCoef = 0.001, geomCoef = 0.01;
    int counter = 0;
    Params target;
    Smoothed cur {};
    FilterDesign des;
    std::vector<Channel> chans;
    Nuke nukeStage;
    Color color;
    Compressor comp;
    AutoWah wah;
    SpinLiquid spin;
    // Output Low Cut (0 Hz .. 1 kHz) and Hi Cut (500 Hz .. 20 kHz): 24 dB/oct Butterworth from KobDSP.
    // Transparent at the edge of their range, gliding cutoff, ~10 ms on/off crossfade.
    kobdsp::CutFilter lowCut { kobdsp::CutFilter::Type::lowCut, 4 };
    kobdsp::CutFilter hiCut { kobdsp::CutFilter::Type::highCut, 4 };
    std::array<Lfo, 2> lfos;
    std::array<double, 2> modOut {};
    FilterSpec designed {};
    std::array<std::atomic<bool>, 2> retrigFlag {};
    std::array<std::atomic<float>, 2> uiPhase {}, uiValue {};
    double hostBpm = 120.0, hostPpq = -1.0;
    // Quantum row state
    double hopEnv = 0, hopH = 0, hopAtk = 0.1, hopRel = 0.01, hopUp = 0.1, hopDown = 0.01;
    bool hopped = false;
    double zeePsi = 0, slipStep = 0.01;
    std::uint32_t rng = 0x2545F491u;
};

} // namespace ssb
