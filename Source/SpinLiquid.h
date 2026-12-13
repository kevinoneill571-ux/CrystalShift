// SpinLiquid.h: a "quantum spin liquid" stage modelled on herbertsmithite, ZnCu3(OH)6Cl2.
// Header-only, no framework dependencies.
//
// The physics it follows (see README, "Spin liquid"):
//  - 12 Cu2+ sites on a kagome lattice (corner-sharing triangles), wrapped on a 2x2 torus.
//    Each site is one tuned delay line; the sites together form a chord.
//  - Neighbouring spins pair into singlets (entangled pairs). A singlet is two delay lines
//    mixed by a rotation, so their energy keeps trading back and forth. The pairing pattern
//    keeps re-arranging (alternating 6-loops flip), so the lattice never settles: it's a
//    superposition of pairings that resonates (Anderson's resonating valence bond liquid).
//  - Energy above the Gap breaks a singlet into two spinons. A spinon is an unpaired site:
//    it rings at its own pitch. Spinons hop through the lattice (spinon at s, neighbour n
//    paired with m: s pairs with n and the spinon lands on m), so the note moves around
//    the chord. Nothing else moves: only the pairing pattern.
//  - Visons: a Z2 gauge field on the bonds puts flux -1 through two hexagons. A spinon's
//    path picks up the gauge sign of every bond it crosses, so carrying a spinon once around
//    a vison flips its phase (mutual semion statistics, exactly as in a Z2 spin liquid).
//    Here the phase is the polarity of the spinon's comb: -1 resonates at odd half-harmonics,
//    so a braided spinon drops an octave and turns hollow. Moving one particle around
//    another changes it.
//  - When the energy falls below the gap, spinons that meet pair up again.
//
// The feedback matrix is always (rotations on disjoint pairs) x diag(gain * polarity) with
// |gain| < 1, so the network is stable whatever the pairing does.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace ssb
{
//==============================================================================
// Kagome lattice on a 2x2 torus: 12 sites, 24 bonds, 4 hexagons, 8 triangles.
// Sublattices A (0,0), B (1/2,0), C (1/4,sqrt3/4) in each unit cell; lattice vectors
// a1 = (1,0), a2 = (1/2, sqrt3/2).
class KagomeLattice
{
public:
    static constexpr int kL = 2;
    static constexpr int kSites = 3 * kL * kL;
    static constexpr int kBonds = 2 * kSites;
    static constexpr int kHexes = kL * kL;
    static constexpr int kMaxSpinons = 4;
    static constexpr double kThetaMax = 0.78539816339744831; // pi/4: a maximally mixed pair

    struct Bond { int a, b, u; }; // u = Z2 gauge field on the bond (+1 / -1)

    KagomeLattice() { build(); seedCovering(); }

    static int site(int x, int y, int s)
    {
        x = ((x % kL) + kL) % kL;
        y = ((y % kL) + kL) % kL;
        return 3 * (y * kL + x) + s;
    }
    static int sublattice(int i) { return i % 3; }
    static int cell(int i) { return i / 3; }

    // Drawing position, in lattice constants.
    static void position(int i, double& px, double& py)
    {
        static constexpr double ox[3] = { 0.0, 0.5, 0.25 }, oy[3] = { 0.0, 0.0, 0.43301270189221935 };
        const int c = cell(i), x = c % kL, y = c / kL, s = sublattice(i);
        px = x + 0.5 * y + ox[s];
        py = y * 0.86602540378443865 + oy[s];
    }
    static void hexCentre(int h, double& px, double& py)
    {
        const int x = h % kL, y = h / kL;
        px = x + 0.5 * y + 0.75;
        py = y * 0.86602540378443865 + 0.43301270189221935;
    }

    const std::array<Bond, kBonds>& bonds() const { return bonds_; }
    const std::array<int, 4>& neighbours(int i) const { return nbr[(size_t) i]; }
    bool adjacent(int a, int b) const { return bondIdx[(size_t) a][(size_t) b] >= 0; }
    int gauge(int a, int b) const { return bonds_[(size_t) bondIdx[(size_t) a][(size_t) b]].u; }
    const std::array<int, 6>& hexagon(int h) const { return hex[(size_t) h]; }

    // Product of the gauge field around a hexagon: -1 = a vison sits there.
    int flux(int h) const
    {
        int f = 1;
        for (int k = 0; k < 6; ++k) f *= gauge(hex[(size_t) h][(size_t) k], hex[(size_t) h][(size_t) ((k + 1) % 6)]);
        return f;
    }

    // ---- state ----
    int partner(int i) const { return partner_[(size_t) i]; }       // -1 = spinon
    int phase(int i) const { return phase_[(size_t) i]; }           // spinon's Z2 phase
    double theta(int i) const { return theta_[(size_t) i]; }        // the pair's mixing angle
    long braids() const { return braids_; }                         // phase flips so far
    int spinons() const
    {
        int n = 0;
        for (int p : partner_) n += p < 0;
        return n;
    }
    bool busy() const { return stage != Stage::Idle; }

    // Begin one move. overGapDb = input energy minus the gap (dB). Returns false if
    // nothing could move (the move then waits for the next tick).
    bool startMove(double overGapDb, double u01a, double u01b)
    {
        if (busy()) return false;
        mv = Move {};
        const int n = spinons();
        const bool excited = overGapDb > 0.0;
        const double pBreak = std::clamp(overGapDb / 12.0, 0.2, 1.0);

        if (excited && n < kMaxSpinons && u01a < pBreak) return planBreak(u01b);
        if (n > 0)
        {
            if (! excited && planRecombine(u01b)) return true;
            if (planHop(u01b)) return true;
        }
        return planResonance(u01b);
    }

    // Ramp the angles of the pairs in the current move. step = radians per sample.
    void advance(double step)
    {
        if (stage == Stage::Down)
        {
            bool done = true;
            for (int k = 0; k < mv.nRm; ++k)
            {
                auto [a, b] = mv.rm[(size_t) k];
                const double t = std::max(0.0, theta_[(size_t) a] - step);
                theta_[(size_t) a] = theta_[(size_t) b] = t;
                done = done && t <= 0.0;
            }
            if (done)
            {
                rewire();
                stage = mv.nAdd > 0 ? Stage::Up : Stage::Idle;
            }
        }
        else if (stage == Stage::Up)
        {
            bool done = true;
            for (int k = 0; k < mv.nAdd; ++k)
            {
                auto [a, b] = mv.add[(size_t) k];
                const double t = std::min(kThetaMax, theta_[(size_t) a] + step);
                theta_[(size_t) a] = theta_[(size_t) b] = t;
                done = done && t >= kThetaMax;
            }
            if (done) stage = Stage::Idle;
        }
    }

    // Every site is either a spinon or in a pair whose other end points back.
    bool consistent() const
    {
        for (int i = 0; i < kSites; ++i)
        {
            const int p = partner_[(size_t) i];
            if (p >= 0 && (partner_[(size_t) p] != i || ! adjacent(i, p))) return false;
        }
        return spinons() % 2 == 0;
    }

    // For tests: move a spinon from s across the bonds s-n and n-m (as a hop does) and
    // return the phase picked up.
    int hopPhase(int s, int n, int m) const { return gauge(s, n) * gauge(n, m); }

private:
    struct Move
    {
        std::array<std::pair<int, int>, 3> rm {}, add {};
        int nRm = 0, nAdd = 0;
        int from = -1, to = -1, phase = 1; // a hop carries a spinon from -> to
        bool isBreak = false;
    };
    enum class Stage { Idle, Down, Up };

    void build()
    {
        for (auto& row : bondIdx) row.fill(-1);
        int nb = 0;
        auto addBond = [&](int a, int b) {
            bonds_[(size_t) nb] = { a, b, 1 };
            bondIdx[(size_t) a][(size_t) b] = bondIdx[(size_t) b][(size_t) a] = nb;
            ++nb;
        };
        for (int y = 0; y < kL; ++y)
            for (int x = 0; x < kL; ++x)
            {
                const int A = site(x, y, 0), B = site(x, y, 1), C = site(x, y, 2);
                addBond(A, B); addBond(A, C); addBond(B, C);   // up triangle
                addBond(A, site(x - 1, y, 1));                   // down triangles
                addBond(A, site(x, y - 1, 2));
                addBond(B, site(x + 1, y - 1, 2));
            }
        std::array<int, kSites> cnt {};
        for (const auto& b : bonds_)
        {
            nbr[(size_t) b.a][(size_t) cnt[(size_t) b.a]++] = b.b;
            nbr[(size_t) b.b][(size_t) cnt[(size_t) b.b]++] = b.a;
        }
        for (int y = 0; y < kL; ++y)
            for (int x = 0; x < kL; ++x)
                hex[(size_t) (y * kL + x)] = { site(x, y, 1), site(x + 1, y, 0), site(x + 1, y, 2),
                                               site(x, y + 1, 1), site(x, y + 1, 0), site(x, y, 2) };
        // Two visons: flip the gauge on two bonds of the up triangle in cell (0,0). Each
        // bond belongs to one hexagon, so those two hexagons get flux -1 and the triangle
        // (two flips) stays +1. The flipped bonds are the "string" between the visons.
        bonds_[(size_t) bondIdx[(size_t) site(0, 0, 0)][(size_t) site(0, 0, 1)]].u = -1;
        bonds_[(size_t) bondIdx[(size_t) site(0, 0, 0)][(size_t) site(0, 0, 2)]].u = -1;
    }

    // Any perfect matching to start from (backtracking; 12 sites is instant).
    void seedCovering()
    {
        partner_.fill(-1);
        phase_.fill(1);
        theta_.fill(0.0);
        match(0);
        for (int i = 0; i < kSites; ++i)
            if (partner_[(size_t) i] >= 0) theta_[(size_t) i] = kThetaMax;
    }
    bool match(int i)
    {
        while (i < kSites && partner_[(size_t) i] >= 0) ++i;
        if (i >= kSites) return true;
        for (int n : nbr[(size_t) i])
            if (partner_[(size_t) n] < 0)
            {
                partner_[(size_t) i] = n; partner_[(size_t) n] = i;
                if (match(i + 1)) return true;
                partner_[(size_t) i] = partner_[(size_t) n] = -1;
            }
        return false;
    }

    bool planBreak(double u)
    {
        std::array<int, kSites> paired {};
        int np = 0;
        for (int i = 0; i < kSites; ++i)
            if (partner_[(size_t) i] > i) paired[(size_t) np++] = i;
        if (np == 0) return false;
        const int a = paired[(size_t) std::min(np - 1, (int) (u * np))];
        mv.rm[0] = { a, partner_[(size_t) a] };
        mv.nRm = 1;
        mv.isBreak = true;
        stage = Stage::Down;
        return true;
    }

    bool planRecombine(double u)
    {
        std::array<std::pair<int, int>, kBonds> cand {};
        int nc = 0;
        for (const auto& b : bonds_)
            if (partner_[(size_t) b.a] < 0 && partner_[(size_t) b.b] < 0) cand[(size_t) nc++] = { b.a, b.b };
        if (nc == 0) return false;
        mv.add[0] = cand[(size_t) std::min(nc - 1, (int) (u * nc))];
        mv.nAdd = 1;
        stage = Stage::Down; // nothing to ramp down: rewires at once, then ramps up
        return true;
    }

    bool planHop(double u)
    {
        struct H { int s, n, m; };
        std::array<H, kMaxSpinons * 4> cand {};
        int nc = 0;
        for (int s = 0; s < kSites; ++s)
            if (partner_[(size_t) s] < 0)
                for (int n : nbr[(size_t) s])
                    if (partner_[(size_t) n] >= 0 && nc < (int) cand.size())
                        cand[(size_t) nc++] = { s, n, partner_[(size_t) n] };
        if (nc == 0) return false;
        const H h = cand[(size_t) std::min(nc - 1, (int) (u * nc))];
        mv.rm[0] = { h.n, h.m };
        mv.nRm = 1;
        mv.add[0] = { h.s, h.n };
        mv.nAdd = 1;
        mv.from = h.s;
        mv.to = h.m;
        mv.phase = hopPhase(h.s, h.n, h.m);
        stage = Stage::Down;
        return true;
    }

    // Alternating 6-loop a-b=c-d=e-f=a (= paired, - bond): flip it to b-c, d-e, f-a.
    bool planResonance(double u)
    {
        struct R { int a, b, c, d, e, f; };
        std::array<R, 64> cand {};
        int nc = 0;
        for (int a = 0; a < kSites; ++a)
        {
            const int b = partner_[(size_t) a];
            if (b < a) continue; // each loop found from its lowest paired start once per direction
            for (int c : nbr[(size_t) b])
            {
                const int d = partner_[(size_t) c];
                if (c == a || d < 0 || d == a || d == b) continue;
                for (int e : nbr[(size_t) d])
                {
                    const int f = partner_[(size_t) e];
                    if (f < 0 || e == a || e == b || e == c || f == a || f == b || f == c || f == d) continue;
                    if (adjacent(f, a) && nc < (int) cand.size()) cand[(size_t) nc++] = { a, b, c, d, e, f };
                }
            }
        }
        if (nc == 0) return false;
        const R r = cand[(size_t) std::min(nc - 1, (int) (u * nc))];
        mv.rm = { std::pair { r.a, r.b }, std::pair { r.c, r.d }, std::pair { r.e, r.f } };
        mv.nRm = 3;
        mv.add = { std::pair { r.b, r.c }, std::pair { r.d, r.e }, std::pair { r.f, r.a } };
        mv.nAdd = 3;
        stage = Stage::Down;
        return true;
    }

    void rewire()
    {
        for (int k = 0; k < mv.nRm; ++k)
        {
            auto [a, b] = mv.rm[(size_t) k];
            partner_[(size_t) a] = partner_[(size_t) b] = -1;
            theta_[(size_t) a] = theta_[(size_t) b] = 0.0;
            if (mv.isBreak) phase_[(size_t) a] = phase_[(size_t) b] = 1; // fresh spinons
        }
        if (mv.from >= 0)
        {
            phase_[(size_t) mv.to] = phase_[(size_t) mv.from] * mv.phase;
            if (mv.phase < 0) ++braids_;
            phase_[(size_t) mv.from] = 1;
        }
        for (int k = 0; k < mv.nAdd; ++k)
        {
            auto [a, b] = mv.add[(size_t) k];
            partner_[(size_t) a] = b;
            partner_[(size_t) b] = a;
            theta_[(size_t) a] = theta_[(size_t) b] = 0.0;
            phase_[(size_t) a] = phase_[(size_t) b] = 1;
        }
    }

    std::array<Bond, kBonds> bonds_ {};
    std::array<std::array<int, kSites>, kSites> bondIdx {};
    std::array<std::array<int, 4>, kSites> nbr {};
    std::array<std::array<int, 6>, kHexes> hex {};

    std::array<int, kSites> partner_ {};
    std::array<int, kSites> phase_ {};
    std::array<double, kSites> theta_ {};
    long braids_ = 0;
    Stage stage = Stage::Idle;
    Move mv {};
};

//==============================================================================
// The audio side: 12 delay lines (one per Cu site) whose feedback is mixed by the
// lattice's pairing. Mono in (the crystal's wet signal), stereo out (sites panned by
// where they sit on the lattice). The energy that breaks singlets is the dry input.
class SpinLiquid
{
public:
    static constexpr int kSites = KagomeLattice::kSites;
    static constexpr double kMinLatticeHz = 30.0;

    struct Settings
    {
        double gapDb = -30.0;      // input level needed to break a singlet
        double exchangeHz = 2.0;   // J: how often the pairing moves (mean rate of moves)
        double latticeHz = 110.0;  // root pitch of the site chord
        double coherenceS = 1.5;   // T60 of the lines
    };

    // Pitch of each site relative to the Lattice root: a major triad per unit cell
    // (A, B, C = 1, 5/4, 3/2), cells stacked at 1, 3/2, 2, 3. A hair of detune per site
    // keeps coincident pitches from locking.
    static double siteRatio(int i)
    {
        static constexpr double sub[3] = { 1.0, 1.25, 1.5 }, cellMul[4] = { 1.0, 1.5, 2.0, 3.0 };
        return sub[i % 3] * cellMul[(i / 3) % 4] * (1.0 + 0.0013 * i);
    }

    void prepare(double sampleRate)
    {
        fs = sampleRate;
        bufLen = (int) std::ceil(fs / kMinLatticeHz) + 8;
        for (auto& b : buf) b.assign((size_t) bufLen, 0.0);
        envAtk = 1.0 - std::exp(-1.0 / (0.005 * fs));
        envRel = 1.0 - std::exp(-1.0 / (0.200 * fs));
        lenSmooth = 1.0 - std::exp(-1.0 / (0.030 * fs));
        signSmooth = 1.0 - std::exp(-1.0 / (0.012 * fs));

        double minX = 1e9, maxX = -1e9;
        std::array<double, kSites> px {};
        for (int i = 0; i < kSites; ++i)
        {
            double y;
            KagomeLattice::position(i, px[(size_t) i], y);
            minX = std::min(minX, px[(size_t) i]);
            maxX = std::max(maxX, px[(size_t) i]);
        }
        for (int i = 0; i < kSites; ++i)
        {
            const double pan = (px[(size_t) i] - minX) / (maxX - minX);
            panL[(size_t) i] = std::cos(0.5 * 3.14159265358979 * pan);
            panR[(size_t) i] = std::sin(0.5 * 3.14159265358979 * pan);
            inj[(size_t) i] = (i % 2) ? -1.0 : 1.0;
        }
        reset();
    }

    void reset()
    {
        for (auto& b : buf) std::fill(b.begin(), b.end(), 0.0);
        lattice = KagomeLattice {};
        rng = 0x2545F491u;
        writePos = 0;
        env = 0.0;
        wait = 0.0;
        counter = 0;
        primed = false;
        sg.fill(1.0);
        publish();
    }

    // One sample. `in` = the wet signal (mono), `energy` = dry input peak (linear).
    std::pair<double, double> process(double in, double energy, const Settings& s)
    {
        // 1. Energy in: an envelope on the dry input, against the gap.
        env += (energy > env ? envAtk : envRel) * (energy - env);
        envDb = 20.0 * std::log10(env + 1e-9);

        // 2. The lattice moves at random times, at a mean rate of J per second.
        const double J = std::clamp(s.exchangeHz, 0.05, 100.0);
        if (! lattice.busy())
        {
            wait -= 1.0;
            if (wait <= 0.0)
            {
                lattice.startMove(envDb - s.gapDb, uniform(), uniform());
                wait = std::max(1.0, -std::log(1.0 - uniform()) * fs / J);
            }
        }
        const double rampS = std::min(0.020, 0.25 / J);
        lattice.advance(KagomeLattice::kThetaMax / std::max(1.0, rampS * fs));

        // 3. Line lengths and losses (every 16 samples).
        if (counter-- <= 0)
        {
            counter = 15;
            const double root = std::clamp(s.latticeHz, kMinLatticeHz, 0.2 * fs);
            const double t60 = std::max(0.02, s.coherenceS);
            for (int i = 0; i < kSites; ++i)
            {
                const double len = std::clamp(fs / (root * siteRatio(i)), 2.0, (double) bufLen - 4.0);
                lenT[(size_t) i] = len;
                gain[(size_t) i] = std::pow(10.0, -3.0 * len / (t60 * fs));
                inGain[(size_t) i] = std::sqrt(1.0 - gain[(size_t) i] * gain[(size_t) i]);
            }
            makeup = std::pow(10.0, std::clamp(6.6 + 1.25 * std::log2(t60 / 1.5), 3.0, 12.0) / 20.0);
            if (! primed) { lenC = lenT; primed = true; }
        }

        // 4. Read every line.
        std::array<double, kSites> o {}, v {};
        for (int i = 0; i < kSites; ++i)
        {
            lenC[(size_t) i] += lenSmooth * (lenT[(size_t) i] - lenC[(size_t) i]);
            double rp = writePos - lenC[(size_t) i];
            if (rp < 0) rp += bufLen;
            const int i0 = (int) rp;
            const int i1 = i0 + 1 >= bufLen ? 0 : i0 + 1;
            const double fr = rp - i0;
            const auto& b = buf[(size_t) i];
            o[(size_t) i] = b[(size_t) i0] + fr * (b[(size_t) i1] - b[(size_t) i0]);
        }

        // 5. Feedback: loss and polarity per line (a spinon carries its Z2 phase), then
        //    each singlet rotates its two lines into each other.
        for (int i = 0; i < kSites; ++i)
        {
            const double target = lattice.partner(i) < 0 ? (double) lattice.phase(i) : 1.0;
            sg[(size_t) i] += signSmooth * (target - sg[(size_t) i]);
            v[(size_t) i] = o[(size_t) i] * gain[(size_t) i] * sg[(size_t) i];
        }
        for (int i = 0; i < kSites; ++i)
        {
            const int p = lattice.partner(i);
            if (p <= i) continue;
            const double th = lattice.theta(i);
            if (th <= 0.0) continue;
            const double c = std::cos(th), sn = std::sin(th);
            const double a = v[(size_t) i], b = v[(size_t) p];
            v[(size_t) i] = c * a + sn * b;
            v[(size_t) p] = -sn * a + c * b;
        }

        // 6. Write (input injected into every site), and mix the output.
        double L = 0.0, R = 0.0;
        for (int i = 0; i < kSites; ++i)
        {
            double w = v[(size_t) i] + inGain[(size_t) i] * inj[(size_t) i] * in;
            if (! std::isfinite(w)) w = 0.0;
            buf[(size_t) i][(size_t) writePos] = w;
            L += panL[(size_t) i] * o[(size_t) i];
            R += panR[(size_t) i] * o[(size_t) i];
        }
        if (++writePos >= bufLen) writePos = 0;
        // 1/sqrt(6) (half the sites per side), plus make-up for the high-frequency damping
        // the interpolated reads add on every pass (more passes at longer Coherence).
        const double norm = 0.40824829046386 * makeup;
        L = 1.5 * std::tanh(L * norm / 1.5);
        R = 1.5 * std::tanh(R * norm / 1.5);
        return { L, R };
    }

    const KagomeLattice& state() const { return lattice; }

    // ---- for the UI (written once per block, read by the editor) ----
    void publish()
    {
        for (int i = 0; i < kSites; ++i)
        {
            uiPartner[(size_t) i].store((std::int8_t) lattice.partner(i));
            uiPhase[(size_t) i].store((std::int8_t) lattice.phase(i));
            uiTheta[(size_t) i].store((float) lattice.theta(i));
        }
        uiBraids.store((int) lattice.braids());
        uiEnvDb.store((float) envDb);
    }
    int uiPartnerOf(int i) const { return uiPartner[(size_t) i].load(); }
    int uiPhaseOf(int i) const { return uiPhase[(size_t) i].load(); }
    float uiThetaOf(int i) const { return uiTheta[(size_t) i].load(); }
    int uiBraidCount() const { return uiBraids.load(); }
    float uiEnergyDb() const { return uiEnvDb.load(); }

private:
    double uniform()
    {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (rng >> 8) * (1.0 / 16777216.0);
    }

    double fs = 48000.0;
    int bufLen = 1;
    std::array<std::vector<double>, kSites> buf;
    std::array<double, kSites> lenT {}, lenC {}, gain {}, inGain {}, panL {}, panR {}, inj {}, sg {};
    KagomeLattice lattice;
    std::uint32_t rng = 0x2545F491u;
    int writePos = 0, counter = 0;
    bool primed = false;
    double env = 0.0, envDb = -180.0, wait = 0.0, makeup = 1.0;
    double envAtk = 0.1, envRel = 0.001, lenSmooth = 0.001, signSmooth = 0.001;

    std::array<std::atomic<std::int8_t>, kSites> uiPartner {}, uiPhase {};
    std::array<std::atomic<float>, kSites> uiTheta {};
    std::atomic<int> uiBraids { 0 };
    std::atomic<float> uiEnvDb { -180.f };
};

} // namespace ssb
