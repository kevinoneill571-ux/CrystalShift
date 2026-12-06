// Offline checks for SSBCore.h:  clang++ -std=c++17 -O2 -I../Source test_core.cpp -o test_core && ./test_core
#include "SSBCore.h"
#include <chrono>
#include <cstdio>
#include <random>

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

    std::printf(failures ? "\n%d FAILURE(S)\n" : "\nall checks passed\n", failures);
    return failures ? 1 : 0;
}
