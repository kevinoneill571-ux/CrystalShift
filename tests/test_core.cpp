// Offline checks for SSBCore.h:  clang++ -std=c++17 -O2 -I../Source -I../../KobDSP/include test_core.cpp -o test_core && ./test_core
#include "SSBCore.h"
#include "Presets.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <algorithm>

using namespace ssb;
static int failures = 0;
static void check(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "pass" : "FAIL", what);
    if (! ok) ++failures;
}
static double db(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }

// Amplitude of the component at f Hz in a real signal (single-bin DFT, Hann window).
static double toneAmp(const std::vector<float>& x, double f, double fs, size_t start)
{
    cd acc {};
    double wsum = 0;
    const size_t n = x.size() - start;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * i / (n - 1));
        acc += w * (double) x[start + i] * std::polar(1.0, -kTwoPi * f * (double) i / fs);
        wsum += w;
    }
    return 2.0 * std::abs(acc) / wsum;
}

static std::vector<float> runTone(Params p, double f, double fs, int n, double amp = 0.25)
{
    Engine e;
    e.setParams(p);
    e.prepare(fs, 1);
    std::vector<float> x((size_t) n);
    for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (amp * std::sin(kTwoPi * f * i / fs));
    float* ch[1] = { x.data() };
    e.process(ch, 1, n);
    return x;
}

int main()
{
    const double fs = 48000.0;

    std::printf("Hilbert pair: opposite-sideband rejection\n");
    {
        double worst = -999;
        for (double f : { 30.0, 50.0, 100.0, 300.0, 1000.0, 5000.0, 12000.0, 20000.0 })
        {
            HilbertPair h;
            cd pos {}, neg {};
            const int n = 96000;
            for (int i = 0; i < n; ++i)
            {
                const cd z = h.process(std::cos(kTwoPi * f * i / fs));
                if (i >= n / 2)
                {
                    pos += z * std::polar(1.0, -kTwoPi * f * i / fs);
                    neg += z * std::polar(1.0, kTwoPi * f * i / fs);
                }
            }
            const double rej = db(std::abs(neg) / std::abs(pos));
            worst = std::max(worst, f >= 50.0 ? rej : -999.0);
            std::printf("    %7.0f Hz  image %6.1f dB\n", f, rej);
        }
        check(worst < -35.0, "image rejection better than -35 dB from 50 Hz to 20 kHz");
    }

    std::printf("Crystal filter responses (dB)\n");
    struct Case { const char* name; FilterSpec s; };
    for (Case cs : { Case { "SSB 2.4k / 6p / 0.5dB", { 2400, 0, 6, 0.5 } },
                     Case { "CW 250 / 8p / 1dB", { 250, 0, 8, 1.0 } },
                     Case { "Wide 18k / 4p / 0dB", { 18000, 0, 4, 0.0 } } })
    {
        const FilterDesign d = designCrystalFilter(cs.s, fs);
        std::printf("  %s: passband %.0f..%.0f Hz\n", cs.name, d.loHz, d.hiHz);
        double pbMax = -1e9, pbMin = 1e9;
        for (int i = 2; i <= 98; ++i)
        {
            const double f = d.loHz + (d.hiHz - d.loHz) * i / 100.0;
            const double m = db(std::abs(d.response(f, fs)));
            pbMax = std::max(pbMax, m); pbMin = std::min(pbMin, m);
        }
        const double bw = d.hiHz - d.loHz;
        const double below = db(std::abs(d.response(d.loHz - 0.5 * bw, fs)));
        const double above = db(std::abs(d.response(d.hiHz + 0.5 * bw, fs)));
        const double mirror = db(std::abs(d.response(-d.centreHz, fs)));
        std::printf("    passband %.2f..%.2f dB | lo-0.5BW %.1f | hi+0.5BW %.1f | mirror(-fc) %.1f\n",
                    pbMin, pbMax, below, above, mirror);
        for (double r : { -0.5, -0.2, -0.1, -0.05, 0.0, 0.5, 1.0, 1.05, 1.1, 1.2, 1.5 })
        {
            const double f = r < 0 ? d.loHz + r * bw : (r <= 1.0 ? d.loHz + r * bw : d.hiHz + (r - 1.0) * bw);
            std::printf("      %8.0f Hz  %7.1f dB\n", f, db(std::abs(d.response(f, fs))));
        }
        check(pbMax < 0.05 && pbMax > -0.05, "passband peak normalised to 0 dB");
        check(above < below - 6.0 || cs.s.bandwidthHz > 10000, "upper skirt steeper than lower (lopsided)");
        check(mirror < -40.0 || cs.s.bandwidthHz > 10000, "mirror frequency (-fc) rejected > 40 dB (narrow modes)");
    }

    std::printf("Frequency shift, USB: 1000 Hz in, detune +100 Hz\n");
    {
        Params p; p.detuneHz = 100; p.bandwidthHz = 2400; p.mix = 1;
        auto y = runTone(p, 1000, fs, 96000);
        const double a1100 = toneAmp(y, 1100, fs, 48000), a900 = toneAmp(y, 900, fs, 48000), a1000 = toneAmp(y, 1000, fs, 48000);
        std::printf("    1100: %.1f dB  900: %.1f dB  1000: %.1f dB (re: 0.25 in)\n", db(a1100 / .25), db(a900 / .25), db(a1000 / .25));
        check(std::abs(db(a1100 / .25)) < 1.0, "shifted tone at unity gain");
        check(db(a900 / a1100) < -35.0, "image (900 Hz) suppressed > 35 dB");
    }

    std::printf("LSB: 1000 Hz in, detune 0 -> inverted onto lo+hi-1000\n");
    {
        Params p; p.sideband = 1; p.bandwidthHz = 2400;
        auto y = runTone(p, 1000, fs, 96000);
        const double fo = 300 + 2700 - 1000;
        const double a = toneAmp(y, fo, fs, 48000), a1000 = toneAmp(y, 1000, fs, 48000);
        std::printf("    %.0f Hz: %.1f dB   1000 Hz: %.1f dB\n", fo, db(a / .25), db(a1000 / .25));
        check(std::abs(db(a / .25)) < 1.0 && db(a1000 / a) < -35.0, "spectrum inverted within passband");
    }

    std::printf("Stability: noise, feedback 0.95, drive 30 dB, CW width, automation\n");
    {
        std::mt19937 rng(1);
        std::normal_distribution<float> nd(0.f, 0.3f);
        Engine e;
        Params p; p.feedback = 0.95; p.driveDb = 30; p.bandwidthHz = 250; p.poles = 8; p.rippleDb = 3; p.spreadHz = 5;
        e.setParams(p);
        e.prepare(fs, 2);
        std::vector<float> L(512), R(512);
        double peak = 0; bool finite = true;
        std::uniform_real_distribution<double> ud(0, 1);
        const auto t0 = std::chrono::steady_clock::now();
        const int blocks = 2000; // ~21 s of audio
        for (int b = 0; b < blocks; ++b)
        {
            if (b % 25 == 0)
            {
                p.detuneHz = -1000 + 2000 * ud(rng);
                p.bandwidthHz = std::exp(std::log(250.0) + ud(rng) * std::log(80.0));
                p.poles = 4 + (int) (ud(rng) * 5);
                p.rippleDb = 3 * ud(rng);
                p.sideband = ud(rng) > 0.5;
                p.feedback = -0.95 + 1.9 * ud(rng);
                p.ifShiftHz = -1000 + 2000 * ud(rng);
                p.nuke = ud(rng) > 0.5;
                p.colorAmount = ud(rng); p.colorBand = (int) (ud(rng) * 3);
                p.compAmount = ud(rng); p.compRatio = (int) (ud(rng) * 4);
                p.wahDepth = ud(rng); p.wahRateHz = 0.1 + 8 * ud(rng);
                p.lowCutOn = ud(rng) > 0.5; p.lowCutHz = 1000 * ud(rng);
                p.hiCutOn = ud(rng) > 0.5; p.hiCutHz = 500 * std::pow(40.0, ud(rng));
                for (auto& l : p.lfo)
                {
                    l.wave = (int) (ud(rng) * 9); l.depth = ud(rng); l.offset = ud(rng) - 0.5; l.rateHz = 0.05 + 30 * ud(rng);
                    l.sync = ud(rng) > 0.5; l.syncIndex = (int) (ud(rng) * 15); l.jitter = ud(rng); l.smooth = ud(rng);
                    l.shape = 2 * ud(rng) - 1; l.steps = ud(rng) > 0.5 ? 2 + (int) (ud(rng) * 22) : 0; l.unipolar = ud(rng) > 0.5;
                    l.target = (int) (ud(rng) * kNumModTargets);
                }
                p.driveDb = 30 * ud(rng);
                e.setParams(p);
            }
            for (int i = 0; i < 512; ++i) { L[(size_t) i] = nd(rng); R[(size_t) i] = nd(rng); }
            float* io[2] = { L.data(), R.data() };
            e.process(io, 2, 512);
            for (int i = 0; i < 512; ++i)
            {
                finite &= std::isfinite(L[(size_t) i]) && std::isfinite(R[(size_t) i]);
                peak = std::max<double>(peak, std::max(std::abs(L[(size_t) i]), std::abs(R[(size_t) i])));
            }
        }
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const double audio = blocks * 512 / fs;
        std::printf("    peak %.2f, %.1f s audio in %.3f s CPU (%.1f%% of one core, stereo)\n", peak, audio, secs, 100 * secs / audio);
        check(finite, "no NaN/Inf");
        check(peak < 20.0, "output bounded");
    }

    std::printf("Nuke: -40 dB vs 0 dB bursts (1 kHz), wet path\n");
    {
        auto burstLevels = [&](bool nuke, double& loudOut, double& quietOut, double& peak) {
            Engine e;
            Params p; p.nuke = nuke;
            e.setParams(p);
            e.prepare(fs, 2);
            const int n = (int) (1.5 * fs); // 0.5 s loud, 1 s quiet
            std::vector<float> L((size_t) n), R((size_t) n);
            for (int i = 0; i < n; ++i)
                L[(size_t) i] = R[(size_t) i] = (float) ((i < n / 3 ? 1.0 : 0.01) * std::sin(kTwoPi * 1000 * i / fs));
            float* io[2] = { L.data(), R.data() };
            e.process(io, 2, n);
            auto rms = [&](int a, int b) { double s = 0; for (int i = a; i < b; ++i) s += (double) L[(size_t) i] * L[(size_t) i]; return std::sqrt(s / (b - a)); };
            loudOut = rms(n / 6, n / 3);
            quietOut = rms(n - n / 8, n);
            peak = 0; for (float v : L) peak = std::max(peak, (double) std::abs(v));
        };
        double l0, q0, p0, l1, q1, p1;
        burstLevels(false, l0, q0, p0);
        burstLevels(true, l1, q1, p1);
        std::printf("    off: loud %.1f dB, quiet %.1f dB (spread %.1f dB)\n", db(l0), db(q0), db(l0 / q0));
        std::printf("    on : loud %.1f dB, quiet %.1f dB (spread %.1f dB), peak %.2f\n", db(l1), db(q1), db(l1 / q1), p1);
        check(std::abs(db(l0 / q0) - 40.0) < 1.0, "off: dynamics untouched");
        check(db(l1 / q1) < 15.0, "on: 40 dB of dynamics squashed below 15 dB");
        check(p1 < 1.2, "on: output peak stays sane");
    }


    std::printf("Color: band-focused saturation (harmonic 3 rel. fundamental, 0.5 amp in)\n");
    {
        auto h3 = [&](int band, double f) {
            Color col; col.prepare(fs, 1);
            double w[3] = { 0, 0, 0 }; w[band] = 1;
            const int n = 48000;
            std::vector<float> y((size_t) n);
            for (int i = 0; i < n; ++i) y[(size_t) i] = (float) col.process(0, 0.5 * std::sin(kTwoPi * f * i / fs), 1.0, w);
            return db(toneAmp(y, 3 * f, fs, n / 2) / toneAmp(y, f, fs, n / 2));
        };
        const double lowOnLow = h3(Color::Lows, 80), lowOnHigh = h3(Color::Lows, 4000);
        const double hiOnHigh = h3(Color::Highs, 5000), hiOnLow = h3(Color::Highs, 80);
        std::printf("    Lows : 80 Hz %.1f dB, 4 kHz %.1f dB\n    Highs: 5 kHz %.1f dB, 80 Hz %.1f dB\n", lowOnLow, lowOnHigh, hiOnHigh, hiOnLow);
        check(lowOnLow > -30 && lowOnHigh < lowOnLow - 25, "Lows saturates the lows, leaves the highs clean");
        check(hiOnHigh > -30 && hiOnLow < hiOnHigh - 25, "Highs saturates the highs, leaves the lows clean");
    }

    std::printf("Compressor 4:1, amount 0.5 (threshold -21 dBFS): static curve\n");
    {
        auto outAt = [&](double inDb) {
            Compressor cp; cp.prepare(fs);
            double g = 1; const double a = std::pow(10.0, inDb / 20);
            for (int i = 0; i < 48000; ++i) g = cp.gainFor(a, 0.5, 4.0); // steady peak level
            return inDb + db(g);
        };
        const double o40 = outAt(-40), o10 = outAt(-10), o0 = outAt(0);
        std::printf("    in -40 -> %.1f, -10 -> %.1f, 0 -> %.1f dB (slope above thr %.2f)\n", o40, o10, o0, (o0 - o10) / 10);
        check(std::abs((o0 - o10) / 10 - 0.25) < 0.03, "slope above threshold is 1/4");
        check(std::abs((o40 + 40) - (o0 - o0) - 6.3) < 0.5, "below threshold: only auto make-up (+6.3 dB)");
    }

    std::printf("Auto-wah: sweep range over one LFO cycle\n");
    {
        AutoWah w; w.prepare(fs, 1);
        double lo = 1e9, hi = 0;
        for (int i = 0; i < (int) fs; ++i) { w.tick(0.0, 1.0); lo = std::min(lo, w.centreHz()); hi = std::max(hi, w.centreHz()); }
        std::printf("    centre %.0f .. %.0f Hz with no input; ", lo, hi);
        double hiEnv = 0;
        for (int i = 0; i < 4800; ++i) { w.tick(0.9, 0.01); hiEnv = std::max(hiEnv, w.centreHz()); }
        std::printf("loud input pushes it to %.0f Hz\n", hiEnv);
        check(lo < 450 && hi > 1100, "LFO sweeps heel to toe");
        check(hiEnv > 1300, "envelope alone (pedal at heel) opens it past 1.3 kHz");
    }

    std::printf("Presets-style chain: everything on, noise in\n");
    {
        Engine e; Params p;
        p.detuneHz = -450; p.ifShiftHz = 300; p.bandwidthHz = 3000; p.colorAmount = 0.7; p.colorBand = 0;
        p.nuke = true; p.wahDepth = 0.8; p.wahRateHz = 1.2; p.compAmount = 0.5;
        e.setParams(p); e.prepare(fs, 2);
        std::mt19937 rng(7); std::normal_distribution<float> nd(0.f, 0.3f);
        std::vector<float> L(48000), R(48000);
        for (size_t i = 0; i < L.size(); ++i) { L[i] = nd(rng); R[i] = nd(rng); }
        float* io[2] = { L.data(), R.data() };
        e.process(io, 2, 48000);
        double pk = 0; bool fin = true;
        for (size_t i = 0; i < L.size(); ++i) { fin &= std::isfinite(L[i]) && std::isfinite(R[i]); pk = std::max(pk, (double) std::abs(L[i])); }
        std::printf("    peak %.2f\n", pk);
        check(fin && pk < 2.0, "finite and bounded");
    }

    std::printf("LFOs (Ableton-style)\n");
    {
        // free-running 2 Hz sine: period from upward zero crossings
        Lfo l; l.prepare(fs, 1);
        LfoSettings s; s.wave = (int) LfoWave::Sine; s.rateHz = 2.0; s.depth = 1.0;
        std::vector<int> ups; double prevV = 0;
        for (int i = 0; i < 3 * (int) fs; ++i) { const double v = l.tick(s, 120, -1); if (prevV < 0 && v >= 0) ups.push_back(i); prevV = v; }
        const double period = ups.size() >= 2 ? (ups.back() - ups.front()) / fs / (double) (ups.size() - 1) : 0;
        std::printf("    free 2 Hz sine period %.4f s\n", period);
        check(std::abs(period - 0.5) < 0.002, "free rate is accurate");

        // tempo sync, 1/4 note at 120 BPM, locked to song position
        Lfo ls; ls.prepare(fs, 2);
        LfoSettings ss; ss.wave = (int) LfoWave::Sine; ss.sync = true; ss.syncIndex = 6; ss.depth = 1.0;
        double v = 0; for (int i = 0; i < 2000; ++i) v = ls.tick(ss, 120, 0.25); // a quarter of the way into a beat
        double v2 = 0; for (int i = 0; i < 2000; ++i) v2 = ls.tick(ss, 120, 7.75);
        std::printf("    synced 1/4: ppq 0.25 -> %.3f, ppq 7.75 -> %.3f\n", v, v2);
        check(v > 0.99 && v2 < -0.99, "synced LFO follows host song position");

        // Phase, Shape, Unipolar, Offset, Hold
        check(std::abs(Lfo::shapeValue(LfoWave::Square, 0.7, 0.5) - 1.0) < 1e-9, "Shape widens the Square pulse");
        Lfo lu; lu.prepare(fs, 3);
        LfoSettings su; su.wave = (int) LfoWave::Bin; su.rateHz = 20; su.depth = 1.0; su.unipolar = true;
        double mn = 9; for (int i = 0; i < (int) fs; ++i) mn = std::min(mn, lu.tick(su, 120, -1));
        check(mn >= -1e-9, "Unipolar never goes below the base value");
        Lfo lh; lh.prepare(fs, 4);
        LfoSettings sh; sh.wave = (int) LfoWave::Up; sh.rateHz = 1.0; sh.depth = 1.0;
        for (int i = 0; i < 12000; ++i) lh.tick(sh, 120, -1);
        sh.hold = true; const double a = lh.tick(sh, 120, -1); double b = a;
        for (int i = 0; i < 12000; ++i) b = lh.tick(sh, 120, -1);
        check(std::abs(a - b) < 0.01, "Hold freezes the output (within the 2 ms anti-click slew)");
        double w[3]; colorBandWeights(0.5, w);
        check(w[0] == 0.5 && w[1] == 0.5 && w[2] == 0.0, "Color Band position crossfades neighbouring bands");
    }

    std::printf("LFO targets: OFF is silent, every target changes the sound\n");
    {
        // A base patch where every control is audible: colour, comp, wah and low cut engaged.
        auto render = [&](int lfoIdx, int tgt, double depth) {
            Engine e; Params p;
            p.colorAmount = 0.5; p.compAmount = 0.5; p.wahDepth = 0.5; p.lowCutOn = true; p.lowCutHz = 200;
            p.hiCutOn = true; p.hiCutHz = 2500;
            p.spreadHz = 10; p.feedback = 0.3; p.driveDb = 6;
            p.liquid = 0.5; p.gapDb = -30; p.exchangeHz = 8;
            p.spurs = 0.3; p.modeHop = 0.5; p.fieldHz = 30; p.timeCrystal = 0.4; p.melt = 0.4;
            auto& l = p.lfo[(size_t) lfoIdx];
            l.wave = (int) LfoWave::Square; l.rateHz = 3.0; l.depth = depth; l.target = tgt;
            // the other LFO drives Detune, so its Rate/Depth are audible targets too
            auto& o = p.lfo[(size_t) (1 - lfoIdx)];
            o.wave = (int) LfoWave::Sine; o.rateHz = 2.0; o.depth = 0.3; o.target = (int) ModTarget::Detune;
            e.setParams(p); e.prepare(fs, 2);
            std::mt19937 rng(9); std::normal_distribution<float> nd(0.f, 0.2f);
            const int n = 24000;
            std::vector<float> L((size_t) n), R((size_t) n);
            for (int i = 0; i < n; ++i) { L[(size_t) i] = nd(rng); R[(size_t) i] = nd(rng); }
            float* io[2] = { L.data(), R.data() }; e.process(io, 2, n);
            L.insert(L.end(), R.begin(), R.end());
            return L;
        };
        auto diffDb = [&](const std::vector<float>& a, const std::vector<float>& b) {
            double s = 0, r = 0;
            for (size_t i = 0; i < a.size(); ++i) { const double d = a[i] - b[i]; s += d * d; r += (double) b[i] * b[i]; }
            return s == 0 ? -999.0 : db(std::sqrt(s / r));
        };
        for (int lfo = 0; lfo < 2; ++lfo)
        {
            const auto ref = render(lfo, 0, 0.0);
            const auto offFull = render(lfo, 0, 1.0);
            double maxAbs = 0; for (size_t i = 0; i < ref.size(); ++i) maxAbs = std::max(maxAbs, (double) std::abs(ref[i] - offFull[i]));
            check(maxAbs == 0.0, lfo == 0 ? "LFO 1 at OFF leaves the sound bit-identical" : "LFO 2 at OFF leaves the sound bit-identical");
            {   // switched off (power), even with a target and full depth: no modulation at all
                auto withOff = [&](int t) {
                    Engine e; Params p;
                    p.colorAmount = 0.5; p.compAmount = 0.5; p.wahDepth = 0.5; p.lowCutOn = true; p.lowCutHz = 200;
                    p.hiCutOn = true; p.hiCutHz = 2500; p.spreadHz = 10; p.feedback = 0.3; p.driveDb = 6;
                    p.liquid = 0.5; p.gapDb = -30; p.exchangeHz = 8;
                    p.spurs = 0.3; p.modeHop = 0.5; p.fieldHz = 30; p.timeCrystal = 0.4; p.melt = 0.4;
                    auto& o = p.lfo[(size_t) (1 - lfo)];
                    o.wave = (int) LfoWave::Sine; o.rateHz = 2.0; o.depth = 0.3; o.target = (int) ModTarget::Detune;
                    auto& l = p.lfo[(size_t) lfo];
                    l.wave = (int) LfoWave::Square; l.rateHz = 3.0; l.depth = t ? 1.0 : 0.0; l.target = t; l.on = t == 0;
                    e.setParams(p); e.prepare(fs, 2);
                    std::mt19937 rng(9); std::normal_distribution<float> nd(0.f, 0.2f);
                    std::vector<float> L(24000), R(24000);
                    for (size_t i = 0; i < L.size(); ++i) { L[i] = nd(rng); R[i] = nd(rng); }
                    float* io[2] = { L.data(), R.data() }; e.process(io, 2, 24000);
                    L.insert(L.end(), R.begin(), R.end());
                    return L;
                };
                const auto a0 = withOff(0), a1 = withOff((int) ModTarget::Bandwidth);
                double m = 0; for (size_t i = 0; i < a0.size(); ++i) m = std::max(m, (double) std::abs(a0[i] - a1[i]));
                check(m == 0.0, "an LFO switched off modulates nothing, even mapped at full depth");
            }
            int changed = 0; bool finite = true;
            for (int t = 1; t < kNumModTargets; ++t)
            {
                const auto y = render(lfo, t, 0.8);
                for (float v : y) finite = finite && std::isfinite(v) && std::abs(v) < 20.f;
                const double d = diffDb(y, ref);
                if (d > -40.0) ++changed;
                else std::printf("    LFO %d -> %s: only %.1f dB difference\n", lfo + 1, modTargetName(t, lfo), d);
            }
            std::printf("    LFO %d: %d of %d targets audibly change the output\n", lfo + 1, changed, kNumModTargets - 1);
            check(finite, "all targets stay finite and bounded");
            check(changed == kNumModTargets - 1, "every target is wired up");
        }
        ModRange r { ModRange::SymSkew, -1000, 1000, 0.4 };
        check(std::abs(r.fromNorm(r.toNorm(123.0)) - 123.0) < 1e-9 && std::abs(r.toNorm(0.0) - 0.5) < 1e-12, "knob-space mapping round-trips");
    }

    std::printf("LFO 2 -> Wah: square LFO toggles the wah on a Wah=0 setting\n");
    {
        auto run = [&](bool lfoOn) {
            Engine e; Params p; p.wahDepth = 0.0;
            p.lfo[1].wave = (int) LfoWave::Square; p.lfo[1].rateHz = 1.0; p.lfo[1].depth = lfoOn ? 1.0 : 0.0; p.lfo[1].unipolar = true;
            p.lfo[1].target = (int) ModTarget::Wah;
            e.setParams(p); e.prepare(fs, 1);
            std::mt19937 rng(3); std::normal_distribution<float> nd(0.f, 0.2f);
            std::vector<float> x((size_t) fs); for (auto& v : x) v = nd(rng);
            float* io[1] = { x.data() }; e.process(io, 1, (int) fs);
            return x;
        };
        const auto off = run(false), on = run(true);
        auto diff = [&](int a, int b) { double s = 0, r = 0; for (int i = a; i < b; ++i) { const double d = on[(size_t) i] - off[(size_t) i]; s += d * d; r += (double) off[(size_t) i] * off[(size_t) i]; } return db(std::sqrt(s / r)); };
        const double first = diff(2400, 23000), second = diff(26000, 47000);
        std::printf("    difference vs no LFO: first half %.1f dB, second half %.1f dB\n", first, second);
        check(first > -10.0 && second < -60.0, "wah engaged on the high half of the cycle only");
    }

    std::printf("Output hi cut (24 dB/oct, after the low cut)\n");
    {
        auto render = [&](bool on, double hz, double f, int n = 48000) {
            Engine e; Params p; p.mix = 0.0; // dry path only
            p.hiCutOn = on; p.hiCutHz = hz;
            e.setParams(p); e.prepare(fs, 1);
            std::vector<float> x((size_t) n);
            for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (0.5 * std::sin(kTwoPi * f * i / fs));
            float* io[1] = { x.data() }; e.process(io, 1, n);
            return toneAmp(x, f, fs, n / 2) / 0.5;
        };
        const double off10k = render(false, 1000, 10000), top10k = render(true, 20000, 10000), top15k = render(true, 20000, 15000);
        const double c100 = render(true, 1000, 100), c1k = render(true, 1000, 1000), c2k = render(true, 1000, 2000), c4k = render(true, 1000, 4000);
        std::printf("    off: 10 kHz %.2f dB | on, knob fully up: 10 kHz %.2f dB, 15 kHz %.2f dB\n", db(off10k), db(top10k), db(top15k));
        std::printf("    on @1 kHz: 100 Hz %.2f, 1 kHz %.1f, 2 kHz %.1f, 4 kHz %.1f dB\n", db(c100), db(c1k), db(c2k), db(c4k));
        check(std::abs(db(off10k)) < 0.01 && std::abs(db(top10k)) < 0.01 && std::abs(db(top15k)) < 0.01, "off, and on with the knob fully up, are transparent");
        check(std::abs(db(c100)) < 0.1 && std::abs(db(c1k) + 3.0) < 0.3 && db(c2k) < -22.0 && db(c4k) < -46.0, "1 kHz setting: -3 dB at 1 kHz, 24 dB/oct above");

        // toggling: on -> off returns exactly to the unfiltered signal
        Engine e; Params p; p.hiCutOn = true; p.hiCutHz = 1500; p.detuneHz = 40; p.colorAmount = 0.5;
        e.setParams(p); e.prepare(fs, 1);
        Engine ref; Params pr = p; pr.hiCutOn = false; ref.setParams(pr); ref.prepare(fs, 1);
        std::mt19937 rng(9); std::normal_distribution<float> nd(0.f, 0.2f);
        std::vector<float> x(48000), y(48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = y[i] = nd(rng);
        float* a[1] = { x.data() }; float* b[1] = { y.data() };
        e.process(a, 1, 24000); ref.process(b, 1, 24000);
        p.hiCutOn = false; e.setParams(p);
        float* a2[1] = { x.data() + 24000 }; float* b2[1] = { y.data() + 24000 };
        e.process(a2, 1, 24000); ref.process(b2, 1, 24000);
        double maxd = 0; for (size_t i = 36000; i < x.size(); ++i) maxd = std::max(maxd, (double) std::abs(x[i] - y[i]));
        check(maxd == 0.0, "switching the hi cut off returns the exact un-cut sound");

        bool presetsOff = true;
        for (const auto& pr2 : crystalPresets())
            for (auto& [k, v] : pr2.values) if (std::string(k) == "hicut" && v > 0.5f) presetsOff = false;
        check(presetsOff, "every crystal preset leaves the hi cut off");
    }

    std::printf("Output low cut (24 dB/oct, end of chain)\n");
    {
        auto render = [&](bool on, double hz, double f, int n = 48000) {
            Engine e; Params p; p.mix = 0.0; // dry path only, so we see the low cut alone
            p.lowCutOn = on; p.lowCutHz = hz;
            e.setParams(p); e.prepare(fs, 1);
            std::vector<float> x((size_t) n);
            for (int i = 0; i < n; ++i) x[(size_t) i] = (float) (0.5 * std::sin(kTwoPi * f * i / fs));
            float* io[1] = { x.data() }; e.process(io, 1, n);
            return toneAmp(x, f, fs, n / 2) / 0.5;
        };
        const double off100 = render(false, 900, 100), on0 = render(true, 0, 100);
        const double c100 = render(true, 1000, 100), c500 = render(true, 1000, 500), c1k = render(true, 1000, 1000), c5k = render(true, 1000, 5000);
        std::printf("    off: 100 Hz %.2f dB | on @0 Hz: 100 Hz %.2f dB\n", db(off100), db(on0));
        std::printf("    on @1 kHz: 100 Hz %.1f, 500 Hz %.1f, 1 kHz %.1f, 5 kHz %.2f dB\n", db(c100), db(c500), db(c1k), db(c5k));
        check(std::abs(db(off100)) < 0.01 && std::abs(db(on0)) < 0.01, "off, and on at 0 Hz, are transparent");
        check(c100 < 1e-3 && std::abs(db(c1k) + 3.0) < 0.3 && std::abs(db(c5k)) < 0.1, "1 kHz setting: -3 dB at 1 kHz, 24 dB/oct below");

        // toggling: on -> off returns exactly to the unfiltered signal
        Engine e; Params p; p.lowCutOn = true; p.lowCutHz = 900; p.detuneHz = 40; p.colorAmount = 0.5;
        e.setParams(p); e.prepare(fs, 1);
        Engine ref; Params pr = p; pr.lowCutOn = false; ref.setParams(pr); ref.prepare(fs, 1);
        std::mt19937 rng(9); std::normal_distribution<float> nd(0.f, 0.2f);
        std::vector<float> x(48000), y(48000);
        for (size_t i = 0; i < x.size(); ++i) x[i] = y[i] = nd(rng);
        float* a[1] = { x.data() }; float* b[1] = { y.data() };
        e.process(a, 1, 24000); ref.process(b, 1, 24000);
        p.lowCutOn = false; e.setParams(p);
        float* a2[1] = { x.data() + 24000 }; float* b2[1] = { y.data() + 24000 };
        e.process(a2, 1, 24000); ref.process(b2, 1, 24000);
        double maxd = 0; for (size_t i = 30000; i < x.size(); ++i) maxd = std::max(maxd, (double) std::abs(x[i] - y[i]));
        check(maxd < 1e-6, "switching off returns to the exact un-cut sound (other settings untouched)");
    }

    std::printf("Presets: shift from colour, no folding, any Poles setting works\n");
    {
        const double c = 299792458.0, ref = c / 529.2e-9, oct = std::pow(2.0, 38);
        const std::pair<const char*, double> colour[] = { { "Amethyst", 425 }, { "Smokey", 590 }, { "Garnet", 650 }, { "Petrified Wood", 750 }, { "Herbertsmithite", 500 } };
        bool shiftsOk = true, foldOk = true, finiteOk = true, presetSetsPoles = false;
        for (const auto& pr : crystalPresets())
        {
            auto get = [&](const char* id, double def) { for (auto& [k, v] : pr.values) if (std::string(k) == id) return (double) v; return def; };
            const double det = get("detune", 0), bw = get("bandwidth", 2400), ifs = get("ifshift", 0);
            for (auto& [n, nm] : colour)
                if (std::string(n) == pr.name && std::abs(det - (c / (nm * 1e-9) - ref) / oct) > 1.0) shiftsOk = false;
            double lo, hi, ce; passbandFor(bw, ifs, fs, lo, hi, ce);
            std::printf("    %-15s shift %+5.0f Hz, %.1f dB ripple, out band %4.0f - %4.0f Hz\n",
                        pr.name, det, get("ripple", 0.5), lo + det, hi + det);
            if (get("poles", -1) != -1) presetSetsPoles = true;
            if (lo + det < 80.0) foldOk = false;

            for (int poles = 4; poles <= 8; ++poles)
            {
            Engine e; Params p;
            p.detuneHz = det; p.bandwidthHz = bw; p.ifShiftHz = ifs; p.poles = poles; p.rippleDb = get("ripple", 0.5);
            p.driveDb = get("drive", 0); p.feedback = get("feedback", 0) / 100; p.colorAmount = get("color", 0) / 100;
            p.colorBand = (int) get("colorband", 0); p.compAmount = get("comp", 0) / 100; p.nuke = get("nuke", 0) > 0.5;
            p.wahDepth = get("wah", 0) / 100; p.wahRateHz = get("wahrate", 1.5);
            e.setParams(p); e.prepare(fs, 2);
            std::mt19937 rng(5); std::normal_distribution<float> nd(0.f, 0.3f);
            std::vector<float> L(48000), R(48000); for (auto& v : L) v = nd(rng); for (auto& v : R) v = nd(rng);
            float* io[2] = { L.data(), R.data() }; e.process(io, 2, 48000);
            for (float v : L) finiteOk = finiteOk && std::isfinite(v) && std::abs(v) < 10.f;
            }
        }
        check(shiftsOk, "shifts match (c/lambda - c/529.2 nm) / 2^38");
        check(foldOk, "every shifted band stays above 80 Hz (no fold through 0 Hz)");
        check(finiteOk, "every preset renders finite and bounded at 4, 5, 6, 7 and 8 poles");
        check(! presetSetsPoles && presetIndependent("poles"), "no preset sets Poles; switching crystals keeps the knob's setting");
    }

    std::printf("Presets: low cut only on Amethyst (800 Hz)\n");
    {
        bool ok = true;
        for (const auto& pr : crystalPresets())
        {
            float on = 0, hz = 0;
            for (const auto& [id, v] : pr.values)
            {
                if (std::string(id) == "lowcut") on = v;
                if (std::string(id) == "lowcutfreq") hz = v;
            }
            const bool amethyst = std::string(pr.name) == "Amethyst";
            std::printf("    %-15s low cut %s%s\n", pr.name, on > 0.5f ? "ON @ " : "off", on > 0.5f ? (std::to_string((int) hz) + " Hz").c_str() : "");
            ok &= amethyst ? (on > 0.5f && hz == 800.f) : (on < 0.5f);
        }
        check(ok, "only Amethyst engages the low cut");
    }

    std::printf("Spin liquid: kagome lattice topology\n");
    {
        KagomeLattice k;
        bool deg4 = true;
        for (int i = 0; i < KagomeLattice::kSites; ++i)
        {
            std::array<int, 4> n = k.neighbours(i);
            std::sort(n.begin(), n.end());
            deg4 = deg4 && std::unique(n.begin(), n.end()) == n.end() && n[0] != i;
        }
        check(deg4, "every Cu site has 4 distinct neighbours (2 triangles)");
        bool hexOk = true;
        for (int h = 0; h < KagomeLattice::kHexes; ++h)
            for (int j = 0; j < 6; ++j) hexOk = hexOk && k.adjacent(k.hexagon(h)[(size_t) j], k.hexagon(h)[(size_t) ((j + 1) % 6)]);
        check(hexOk, "hexagons are closed 6-rings of bonds");
        int visons = 0;
        for (int h = 0; h < KagomeLattice::kHexes; ++h) visons += k.flux(h) < 0;
        std::printf("    %d visons (hexagons with flux -1)\n", visons);
        check(visons == 2, "exactly two visons");
        check(k.consistent() && k.spinons() == 0, "starts as a full singlet covering, no spinons");

        // A spinon carried all the way around a hexagon picks up that hexagon's flux.
        bool braidOk = true;
        for (int h = 0; h < KagomeLattice::kHexes; ++h)
        {
            int ph = 1;
            const auto& r = k.hexagon(h);
            for (int j = 0; j < 6; j += 2) ph *= k.hopPhase(r[(size_t) j], r[(size_t) j + 1], r[(size_t) ((j + 2) % 6)]);
            braidOk = braidOk && ph == k.flux(h);
        }
        check(braidOk, "a loop around a vison gives -1, around an empty hexagon +1");
    }

    std::printf("Spin liquid: energy breaks singlets, braiding flips spinons, silence heals\n");
    {
        SpinLiquid sl; sl.prepare(fs);
        SpinLiquid::Settings st; st.gapDb = -30; st.exchangeHz = 20;
        std::mt19937 rng(4); std::normal_distribution<double> nd(0.0, 0.2);
        int maxSpin = 0; bool consistent = true, bounded = true;
        auto run = [&](int n, double amp) {
            for (int i = 0; i < n; ++i)
            {
                const double x = amp * nd(rng);
                auto [l, r] = sl.process(x, std::abs(x), st);
                bounded = bounded && std::isfinite(l) && std::isfinite(r) && std::abs(l) < 2 && std::abs(r) < 2;
                if (i % 64 == 0) { consistent = consistent && sl.state().consistent(); maxSpin = std::max(maxSpin, sl.state().spinons()); }
            }
        };
        run(48000, 0.001); // -60 dB: under the gap
        const int quietSpinons = maxSpin;
        maxSpin = 0;
        run(48000 * 8, 1.0); // loud: over the gap
        const int loudSpinons = maxSpin;
        const long braids = sl.state().braids();
        run(48000 * 6, 0.0); // silence: spinons recombine
        const int after = sl.state().spinons();
        std::printf("    spinons: quiet %d, loud up to %d, after silence %d | braids %ld\n", quietSpinons, loudSpinons, after, braids);
        check(quietSpinons == 0, "below the gap the singlets stay whole");
        check(loudSpinons >= 2, "energy above the gap makes spinons");
        check(braids > 0, "hopping spinons braid around visons (phase flips)");
        check(after == 0, "silence lets the spinons pair up again");
        check(consistent, "the pairing stays a valid singlet covering throughout");
        check(bounded, "network output finite and bounded");

        // Liquid 0 skips the stage entirely, whatever its other knobs say.
        Engine e0; Params p0; p0.liquid = 0.0; e0.setParams(p0); e0.prepare(fs, 2);
        Engine e1; Params p1 = p0; p1.liquid = 0.0; p1.gapDb = 0; p1.latticeHz = 300; e1.setParams(p1); e1.prepare(fs, 2);
        std::vector<float> a(24000), b(24000), c(24000), d(24000);
        for (size_t i = 0; i < a.size(); ++i) a[i] = c[i] = (float) nd(rng), b[i] = d[i] = (float) nd(rng);
        float* io0[2] = { a.data(), b.data() }; float* io1[2] = { c.data(), d.data() };
        e0.process(io0, 2, 24000); e1.process(io1, 2, 24000);
        double md = 0; for (size_t i = 0; i < a.size(); ++i) md = std::max(md, (double) std::abs(a[i] - c[i]));
        check(md == 0.0, "Liquid 0: the other spin-liquid controls leave the sound bit-identical");
    }

    std::printf("Spin liquid: geometry (visons, topological sector, Zn holes)\n");
    {
        bool solved = true, fluxOk = true, trianglesOk = true, sectorOk = true;
        for (int pat = 0; pat < KagomeLattice::kVisonPatterns; ++pat)
        {
            KagomeLattice home;
            solved = solved && home.setGauge(pat, 0);
            for (int sec = 0; sec < KagomeLattice::kSectors; ++sec)
            {
                KagomeLattice k;
                solved = solved && k.setGauge(pat, sec);
                for (int h = 0; h < KagomeLattice::kHexes; ++h)
                    fluxOk = fluxOk && (k.flux(h) < 0) == (((KagomeLattice::visonTargets(pat) >> h) & 1u) != 0);
                for (int t = 0; t < KagomeLattice::kTriangles; ++t)
                {
                    const auto& T = k.triangle(t);
                    trianglesOk = trianglesOk && k.gauge(T[0], T[1]) * k.gauge(T[1], T[2]) * k.gauge(T[2], T[0]) == 1;
                }
                // each sector bit flips the flux through one hole, relative to the pattern's home sector
                sectorOk = sectorOk && k.wilson(0) == home.wilson(0) * ((sec & 1) ? -1 : 1)
                                    && k.wilson(1) == home.wilson(1) * ((sec & 2) ? -1 : 1);
            }
        }
        check(solved, "every vison pattern and sector has a gauge field");
        check(fluxOk, "visons sit exactly on the pattern's hexagons");
        check(trianglesOk, "no flux through any triangle (visons live on hexagons only)");
        check(sectorOk, "the four sectors are the four signs of flux through the torus's holes");
        KagomeLattice fresh, reset; reset.setGauge(0, 0);
        bool same = true;
        for (int b = 0; b < KagomeLattice::kBonds; ++b) same = same && fresh.bonds()[(size_t) b].u == reset.bonds()[(size_t) b].u;
        check(same, "pattern Pair, sector Home is exactly the original gauge");

        bool defectsOk = true;
        for (int d = 0; d < KagomeLattice::kDefectPatterns; ++d)
        {
            KagomeLattice k; k.setDefects(d);
            const int holes = (int) KagomeLattice::defectSites(d).size();
            defectsOk = defectsOk && k.consistent() && k.holes() == holes && k.spinons() == holes % 2;
        }
        check(defectsOk, "Zn holes: the rest pairs up fully; an odd count leaves exactly one spinon");

        // Vison moves: at T = 0 they only hop or annihilate (count never grows, always even);
        // with heat, pairs appear.
        KagomeLattice k; k.setGauge(4, 0); // crystal: 4 visons
        std::mt19937 vr(5); std::uniform_real_distribution<double> u(0.0, 1.0);
        bool evenNoGrowth = true; int prev = k.visons(), least = prev;
        for (int i = 0; i < 400; ++i)
        {
            k.visonMove(u(vr), u(vr), 0.0);
            const int v = k.visons();
            evenNoGrowth = evenNoGrowth && v % 2 == 0 && v <= prev;
            prev = v; least = std::min(least, v);
        }
        check(evenNoGrowth && least < 4, "cold visons hop and annihilate in pairs, never multiply");
        int most = 0; bool even = true;
        for (int i = 0; i < 400; ++i) { k.visonMove(u(vr), u(vr), 0.6); most = std::max(most, k.visons()); even = even && k.visons() % 2 == 0; }
        check(most >= 2 && even, "heat creates vison pairs (always in pairs)");
    }

    std::printf("Spin liquid: temperature and the lone spinon\n");
    {
        auto quietRun = [&](SpinLiquid::Settings st, int seconds, int& maxSpin, long& braids, bool& ok) {
            SpinLiquid sl; sl.prepare(fs);
            std::mt19937 rng(11); std::normal_distribution<double> nd(0.0, 0.001); // -60 dB: under the gap
            maxSpin = 0; ok = true;
            for (int i = 0; i < 48000 * seconds; ++i)
            {
                const double x = nd(rng);
                auto [l, r] = sl.process(x, std::abs(x), st);
                ok = ok && std::isfinite(l) && std::abs(l) < 2 && std::isfinite(r) && std::abs(r) < 2;
                if (i % 64 == 0) { ok = ok && sl.state().consistent(); maxSpin = std::max(maxSpin, sl.state().spinons()); }
            }
            braids = sl.state().braids();
        };
        SpinLiquid::Settings st; st.gapDb = -30; st.exchangeHz = 14.4;
        int cold, warm, lone; long b0, b1, b2; bool ok0, ok1, ok2;
        quietRun(st, 6, cold, b0, ok0);
        st.temperatureK = 8; st.visonHopHz = 2;
        quietRun(st, 6, warm, b1, ok1);
        st.temperatureK = 0; st.visonHopHz = 0; st.defects = 2; // Triangle: 3 holes
        quietRun(st, 6, lone, b2, ok2);
        std::printf("    quiet input: T=0 %d spinons | T=8 K up to %d | 3 Zn holes up to %d, braids %ld\n", cold, warm, lone, b2);
        check(cold == 0, "cold and quiet: no spinons");
        check(warm >= 2, "at 8 K heat breaks singlets even under the gap");
        check(lone == 1 && b2 > 0, "an odd number of Zn holes leaves one spinon that roams and braids in silence");
        check(ok0 && ok1 && ok2, "pairing stays valid and output bounded with heat, hopping visons and holes");
    }

    std::printf("Quantum row: spurs, mode hop, Zeeman, time crystal\n");
    {
        const int n = 48000; const size_t st = 24000;
        // Melt and Mode Hop's partners at 0: nothing moves
        Params p0; Params pm = p0; pm.melt = 1.0;
        auto a = runTone(p0, 1000, fs, n), b = runTone(pm, 1000, fs, n);
        double md = 0; for (size_t i = 0; i < a.size(); ++i) md = std::max(md, (double) std::abs(a[i] - b[i]));
        check(md == 0.0, "every quantum control at 0 (Melt alone does nothing) is bit-identical");

        // Time crystal: period doubling halves the pitch
        Params pt; pt.timeCrystal = 1.0;
        auto t = runTone(pt, 1000, fs, n);
        const double t500 = toneAmp(t, 500, fs, st), t1k = toneAmp(t, 1000, fs, st);
        std::printf("    time crystal 1 kHz in: 500 Hz %.1f dB, 1 kHz %.1f dB\n", db(t500 / .25), db(t1k / .25));
        check(db(t500 / .25) > -2.0 && db(t1k / t500) < -30.0, "Time Crystal 100%: a 1 kHz tone comes out at 500 Hz");
        Params ptm = pt; ptm.melt = 1.0;
        auto tm = runTone(ptm, 1000, fs, n);
        bool fin = true; double eT = 0, eM = 0, jT = 0, jM = 0, diff = 0;
        for (size_t i = st; i < tm.size(); ++i)
        {
            fin = fin && std::isfinite(tm[i]) && std::abs(tm[i]) < 1.0f;
            eT += (double) t[i] * t[i]; eM += (double) tm[i] * tm[i]; diff += std::abs(tm[i] - t[i]);
            jT = std::max(jT, (double) std::abs(t[i] - t[i - 1])); jM = std::max(jM, (double) std::abs(tm[i] - tm[i - 1]));
        }
        std::printf("    melt: level %.1f dB vs unmelted, biggest sample step x%.2f\n", 10 * std::log10(eM / eT), jM / jT);
        check(fin && diff > 1.0 && 10 * std::log10(eM / eT) > -2.0 && jM < 1.2 * jT, "Melt slips the phase (audibly) without losing level or clicking");

        // Zeeman: mono gives the symmetric anomalous pattern, the carrier line vanishes
        Params pz; pz.fieldHz = 300;
        auto z = runTone(pz, 1000, fs, n);
        const double z0 = toneAmp(z, 1000, fs, st), z1 = toneAmp(z, 1100, fs, st), z5lo = toneAmp(z, 500, fs, st), z5hi = toneAmp(z, 1500, fs, st);
        std::printf("    Zeeman 300 Hz mono: 1000 %.1f | 1100 %.1f | 500 %.1f | 1500 %.1f dB\n", db(z0 / .25), db(z1 / .25), db(z5lo / .25), db(z5hi / .25));
        check(db(z0 / .25) < -30.0 && std::abs(db(z1 / .25) - db(4.0 / 24)) < 1.0 && std::abs(db(z5hi / .25) - db(6.0 / 24)) < 1.0,
              "Zeeman: lines at +-1/3 and +-5/3 of the field with D2 weights, no carrier");
        {   // stereo: L hears sigma+, R hears sigma-
            Engine e; e.setParams(pz); e.prepare(fs, 2);
            std::vector<float> L((size_t) n), R((size_t) n);
            for (int i = 0; i < n; ++i) L[(size_t) i] = R[(size_t) i] = (float) (0.25 * std::sin(kTwoPi * 1000 * i / fs));
            float* io[2] = { L.data(), R.data() }; e.process(io, 2, n);
            const double lUp = toneAmp(L, 1500, fs, st), lDn = toneAmp(L, 500, fs, st);
            const double rUp = toneAmp(R, 1500, fs, st), rDn = toneAmp(R, 500, fs, st);
            check(db(lDn / lUp) < -30.0 && db(rUp / rDn) < -30.0, "Zeeman stereo: sigma+ lines on the left, sigma- on the right");
        }

        // Mode hop: loud input triples the shift, quiet input doesn't
        Params ph; ph.detuneHz = 100; ph.modeHop = 1.0;
        auto loud = runTone(ph, 1000, fs, n, 0.5), quiet = runTone(ph, 1000, fs, n, 0.002);
        const double l13 = toneAmp(loud, 1300, fs, st), l11 = toneAmp(loud, 1100, fs, st);
        const double q13 = toneAmp(quiet, 1300, fs, st), q11 = toneAmp(quiet, 1100, fs, st);
        check(db(l11 / l13) < -30.0 && db(q13 / q11) < -30.0, "Mode Hop: loud input shifts by 3x Detune, quiet by 1x");

        // Spurs: a tone on the first spurious mode gets through only with Spurs up
        Params ps; ps.spurs = 1.0;
        const FilterDesign d = designCrystalFilter(FilterSpec {}, fs);
        const double fsp = d.spurHz[0];
        const double off = toneAmp(runTone(Params {}, fsp, fs, n), fsp, fs, st), on = toneAmp(runTone(ps, fsp, fs, n), fsp, fs, st);
        std::printf("    spur at %.0f Hz: off %.1f dB, on %.1f dB\n", fsp, db(off / .25), db(on / .25));
        check(db(on / .25) > -9.0 && db(on / off) > 20.0, "Spurs open narrow ghost passbands above the crystal band");

        // everything up, max feedback: still bounded
        Params px; px.spurs = 1; px.modeHop = 1; px.fieldHz = 400; px.timeCrystal = 1; px.melt = 1; px.feedback = 0.95; px.detuneHz = 300; px.driveDb = 20;
        Engine e; e.setParams(px); e.prepare(fs, 2);
        std::mt19937 rng(4); std::normal_distribution<float> nd(0.f, 0.5f);
        std::vector<float> L((size_t) n), R((size_t) n);
        for (int i = 0; i < n; ++i) { L[(size_t) i] = nd(rng); R[(size_t) i] = nd(rng); }
        float* io[2] = { L.data(), R.data() }; e.process(io, 2, n);
        bool ok = true; for (int i = 0; i < n; ++i) ok = ok && std::isfinite(L[(size_t) i]) && std::abs(L[(size_t) i]) < 20.f && std::abs(R[(size_t) i]) < 20.f;
        check(ok, "all quantum controls at max with 95% feedback: finite and bounded");
    }

    std::printf(failures ? "\n%d FAILURE(S)\n" : "\nall checks passed\n", failures);
    return failures ? 1 : 0;
}
