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
// Added from Savary & Balents, "Quantum spin liquids: a review" (Rep. Prog. Phys. 80,
// 016502, 2017), which DMRG work puts kagome's ground state in the Z2 (toric-code) class:
//  - Topological sector (sec. 2.1): on a torus a Z2 liquid has four ground states that no
//    local measurement tells apart, set by the gauge flux through the torus's two holes
//    (the Wilson loops). A spinon carried once around a hole picks up that sign.
//  - Vison patterns: visons are the "m" particles. They exist only in pairs (the product
//    of every hexagon's flux is +1), sit on hexagons, and are moved by flipping two bonds
//    of a triangle. Moving a vison around a hole changes the sector, as in the review.
//  - Temperature (sec. 2.6): above T = 0 a spin liquid has no sharp transition, only a
//    crossover: thermally made, dilute quasiparticles. Spinon pairs appear with weight
//    exp(-gap/T) and vison pairs with exp(-2 gap_v/T). Herbertsmithite's visons are
//    thought to be anomalously cheap and slow (sec. 7.3.4, "shake-off" of spinons by m
//    particles), so here the vison gap is lower than the spinon gap.
//  - Defects (sec. 7.3.4): herbertsmithite's Cu/Zn swaps. A Zn on a kagome site leaves a
//    non-magnetic hole: that site falls silent and leaves the pairing, and an odd number
//    of holes always leaves one spinon unpaired.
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
    static constexpr int kTriangles = 2 * kL * kL;

    // Geometric arrangements (choice parameters). Pattern 0 of each is the original model.
    static constexpr int kVisonPatterns = 6;  // Pair, None, Row, Column, Crystal, Wide: see visonTargets()
    static constexpr int kSectors = 4;        // flux through the torus's holes: none, x, y, both
    static constexpr int kDefectPatterns = 6; // Zn holes in the kagome plane, see defectSites()

    struct Bond { int a, b, u; }; // u = Z2 gauge field on the bond (+1 / -1)

    KagomeLattice() { build(); seedCovering(); }

    // Which hexagons hold a vison in each pattern (bit h = hexagon h). The count is always
    // even: on a closed torus visons only come in pairs.
    static unsigned visonTargets(int pattern)
    {
        switch (pattern)
        {
            case 1: return 0u;            // None: a clean RVB liquid
            case 2: return 0b0011u;       // Row: a pair along a1
            case 3: return 0b0101u;       // Column: a pair along a2
            case 4: return 0b1111u;       // Crystal: a vison on every hexagon
            case 5: return 0b1001u;       // Wide: the pair across the long diagonal
            default: return 0b0110u;      // Pair: the original pair (a2 - a1)
        }
    }

    // Which sites a Zn hole replaces, for each defect pattern. None of them sits on a corner
    // shared by both of the default visons' hexagons (A00, A11): a hole there would let every
    // spinon path dodge the pair, and nothing would braid.
    static std::vector<int> defectSites(int pattern)
    {
        switch (pattern)
        {
            case 1: return { site(1, 0, 0), site(0, 1, 0) };                         // Pair, far apart
            case 2: return { site(0, 0, 1), site(1, 0, 1), site(0, 1, 1) };          // Triangle: odd, so a lone spinon
            case 3: return { site(0, 0, 1), site(0, 0, 2), site(1, 1, 1), site(1, 1, 2) }; // Line wrapping the torus
            case 4: return { site(0, 0, 1), site(1, 0, 1), site(0, 1, 1), site(1, 1, 1) }; // Sublattice B
            case 5: return { site(1, 0, 0), site(1, 0, 1), site(1, 0, 2) };          // Cluster: a whole triangle, a lone spinon
            default: return {};                                                        // None
        }
    }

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
    const std::array<int, 3>& triangle(int t) const { return tri[(size_t) t]; }

    // Gauge flux through one of the torus's holes (dir 0 = along a1, 1 = along a2), measured
    // on a fixed loop. With the visons fixed, these two signs label the four topological sectors.
    int wilson(int dir) const
    {
        const auto& L = dir == 0 ? loopX : loopY;
        int w = 1;
        for (int k = 0; k < 4; ++k) w *= gauge(L[(size_t) k], L[(size_t) ((k + 1) % 4)]);
        return w;
    }
    int visons() const
    {
        int n = 0;
        for (int h = 0; h < kHexes; ++h) n += flux(h) < 0;
        return n;
    }

    // Set the gauge field: visons on the pattern's hexagons, every triangle +1, and the
    // sector's flux through the holes flipped (sector bit 0 = x, bit 1 = y). Pattern 0 with
    // sector 0 is exactly the original gauge. Returns false if no gauge satisfies it.
    bool setGauge(int pattern, int sector)
    {
        std::uint32_t base = 0;
        if (pattern <= 0 || pattern >= kVisonPatterns) base = legacyGauge;
        else if (! solveGauge(visonTargets(pattern), 0, 0, base)) return false;
        std::uint32_t sec = 0;
        if ((sector & 3) != 0 && ! solveGauge(0u, sector & 1, (sector >> 1) & 1, sec)) return false;
        const std::uint32_t bits = base ^ sec;
        for (int b = 0; b < kBonds; ++b) bonds_[(size_t) b].u = ((bits >> b) & 1u) ? -1 : 1;
        return true;
    }

    // Replace the pattern's sites with Zn holes and start again from a fresh pairing.
    void setDefects(int pattern)
    {
        vacant_.fill(false);
        for (int i : defectSites(pattern)) vacant_[(size_t) i] = true;
        stage = Stage::Idle;
        seedCovering();
    }
    bool vacant(int i) const { return vacant_[(size_t) i]; }
    int holes() const
    {
        int n = 0;
        for (bool v : vacant_) n += v;
        return n;
    }

    // One vison move: flip two bonds of a triangle that border different hexagons. If one
    // of those hexagons holds a vison it hops to the other; if both do they annihilate; if
    // neither does a new pair is made, accepted with probability pCreate (thermal).
    // Returns true if the gauge changed.
    bool visonMove(double u01a, double u01b, double pCreate)
    {
        struct C { int b1, b2; };
        std::array<C, kTriangles * 3> cand {};
        int nc = 0;
        for (int t = 0; t < kTriangles; ++t)
            for (int k = 0; k < 3; ++k)
            {
                const int b1 = bondIdx[(size_t) tri[(size_t) t][(size_t) k]][(size_t) tri[(size_t) t][(size_t) ((k + 1) % 3)]];
                const int b2 = bondIdx[(size_t) tri[(size_t) t][(size_t) ((k + 1) % 3)]][(size_t) tri[(size_t) t][(size_t) ((k + 2) % 3)]];
                if (bondHex[(size_t) b1] != bondHex[(size_t) b2]) cand[(size_t) nc++] = { b1, b2 };
            }
        if (nc == 0) return false;
        const C c = cand[(size_t) std::min(nc - 1, (int) (u01a * nc))];
        const int v1 = flux(bondHex[(size_t) c.b1]) < 0, v2 = flux(bondHex[(size_t) c.b2]) < 0;
        if (v1 + v2 == 0 && u01b >= pCreate) return false;
        bonds_[(size_t) c.b1].u = -bonds_[(size_t) c.b1].u;
        bonds_[(size_t) c.b2].u = -bonds_[(size_t) c.b2].u;
        return true;
    }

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
        for (int i = 0; i < kSites; ++i) n += partner_[(size_t) i] < 0 && ! vacant_[(size_t) i];
        return n;
    }
    bool busy() const { return stage != Stage::Idle; }

    // Begin one move. overGapDb = input energy minus the gap (dB). pThermal = chance that
    // heat alone breaks a singlet (exp(-gap/T)), tested against u01c. Returns false if
    // nothing could move (the move then waits for the next tick).
    bool startMove(double overGapDb, double u01a, double u01b, double pThermal = 0.0, double u01c = 1.0)
    {
        if (busy()) return false;
        mv = Move {};
        const int n = spinons();
        const bool excited = overGapDb > 0.0;
        const bool thermal = ! excited && u01c < pThermal;
        const double pBreak = std::clamp(overGapDb / 12.0, 0.2, 1.0);

        if (n < kMaxSpinons && ((excited && u01a < pBreak) || thermal)) return planBreak(u01b);
        if (n > 0)
        {
            if (! excited && ! thermal && planRecombine(u01b)) return true;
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
            if (p >= 0 && (partner_[(size_t) p] != i || ! adjacent(i, p) || vacant_[(size_t) i])) return false;
        }
        return spinons() % 2 == (kSites - holes()) % 2;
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
        for (int y = 0; y < kL; ++y)
            for (int x = 0; x < kL; ++x)
            {
                const int c = y * kL + x;
                tri[(size_t) (2 * c)] = { site(x, y, 0), site(x, y, 1), site(x, y, 2) };              // up
                tri[(size_t) (2 * c + 1)] = { site(x, y, 0), site(x - 1, y, 1), site(x, y - 1, 2) }; // down
            }
        bondHex.fill(-1);
        for (int h = 0; h < kHexes; ++h)
            for (int k = 0; k < 6; ++k)
                bondHex[(size_t) bondIdx[(size_t) hex[(size_t) h][(size_t) k]][(size_t) hex[(size_t) h][(size_t) ((k + 1) % 6)]]] = h;
        loopX = { site(0, 0, 0), site(0, 0, 1), site(1, 0, 0), site(1, 0, 1) };
        loopY = { site(0, 0, 0), site(0, 0, 2), site(0, 1, 0), site(0, 1, 2) };

        // Two visons: flip the gauge on two bonds of the up triangle in cell (0,0). Each
        // bond belongs to one hexagon, so those two hexagons get flux -1 and the triangle
        // (two flips) stays +1. The flipped bonds are the "string" between the visons.
        bonds_[(size_t) bondIdx[(size_t) site(0, 0, 0)][(size_t) site(0, 0, 1)]].u = -1;
        bonds_[(size_t) bondIdx[(size_t) site(0, 0, 0)][(size_t) site(0, 0, 2)]].u = -1;
        legacyGauge = 0;
        for (int b = 0; b < kBonds; ++b)
            if (bonds_[(size_t) b].u < 0) legacyGauge |= 1u << b;
    }

    // Solve for a gauge field over GF(2) (bit b set = bond b is -1): hexagon fluxes as
    // `visonBits`, every triangle +1, Wilson loops wx, wy (1 = flux -1). Gaussian elimination
    // on 24 unknowns; free bonds are left +1.
    bool solveGauge(unsigned visonBits, int wx, int wy, std::uint32_t& out) const
    {
        std::vector<std::uint32_t> rows; // bits 0..23 = bonds, bit 24 = right-hand side
        auto cycleRow = [&](const int* v, int len, int rhs) {
            std::uint32_t r = rhs ? (1u << kBonds) : 0u;
            for (int k = 0; k < len; ++k) r ^= 1u << bondIdx[(size_t) v[k]][(size_t) v[(k + 1) % len]];
            rows.push_back(r);
        };
        for (int h = 0; h < kHexes; ++h) cycleRow(hex[(size_t) h].data(), 6, (visonBits >> h) & 1u);
        for (int t = 0; t < kTriangles; ++t) cycleRow(tri[(size_t) t].data(), 3, 0);
        cycleRow(loopX.data(), 4, wx);
        cycleRow(loopY.data(), 4, wy);

        std::array<int, kBonds> pivotRow {};
        pivotRow.fill(-1);
        int rank = 0;
        for (int col = 0; col < kBonds && rank < (int) rows.size(); ++col)
        {
            int p = -1;
            for (int r = rank; r < (int) rows.size(); ++r)
                if ((rows[(size_t) r] >> col) & 1u) { p = r; break; }
            if (p < 0) continue;
            std::swap(rows[(size_t) rank], rows[(size_t) p]);
            for (int r = 0; r < (int) rows.size(); ++r)
                if (r != rank && ((rows[(size_t) r] >> col) & 1u)) rows[(size_t) r] ^= rows[(size_t) rank];
            pivotRow[(size_t) col] = rank++;
        }
        for (int r = rank; r < (int) rows.size(); ++r)
            if (rows[(size_t) r] != 0u) return false; // 0 = 1: inconsistent
        out = 0;
        for (int col = 0; col < kBonds; ++col)
            if (pivotRow[(size_t) col] >= 0 && ((rows[(size_t) pivotRow[(size_t) col]] >> kBonds) & 1u)) out |= 1u << col;
        return true;
    }

    // Any perfect matching to start from (backtracking; 12 sites is instant).
    void seedCovering()
    {
        partner_.fill(-1);
        phase_.fill(1);
        theta_.fill(0.0);
        match(0, (kSites - holes()) % 2); // an odd number of magnetic sites leaves one spinon
        for (int i = 0; i < kSites; ++i)
            if (partner_[(size_t) i] >= 0) theta_[(size_t) i] = kThetaMax;
    }
    bool match(int i, int skips)
    {
        while (i < kSites && (partner_[(size_t) i] >= 0 || vacant_[(size_t) i])) ++i;
        if (i >= kSites) return skips == 0;
        for (int n : nbr[(size_t) i])
            if (partner_[(size_t) n] < 0 && ! vacant_[(size_t) n])
            {
                partner_[(size_t) i] = n; partner_[(size_t) n] = i;
                if (match(i + 1, skips)) return true;
                partner_[(size_t) i] = partner_[(size_t) n] = -1;
            }
        return skips > 0 && match(i + 1, skips - 1); // leave i unpaired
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
            if (partner_[(size_t) b.a] < 0 && partner_[(size_t) b.b] < 0 && ! vacant_[(size_t) b.a] && ! vacant_[(size_t) b.b]) cand[(size_t) nc++] = { b.a, b.b };
        if (nc == 0) return false;
        mv.add[0] = cand[(size_t) std::min(nc - 1, (int) (u * nc))];
        mv.nAdd = 1;
        stage = Stage::Down; // nothing to ramp down: rewires at once, then ramps up
        return true;
    }

    bool planHop(double u)
    {
        struct H { int s, n, m; };
        std::array<H, kSites * 4> cand {};
        int nc = 0;
        for (int s = 0; s < kSites; ++s)
            if (partner_[(size_t) s] < 0 && ! vacant_[(size_t) s])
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
    std::array<std::array<int, 3>, kTriangles> tri {};
    std::array<int, kBonds> bondHex {};
    std::array<int, 4> loopX {}, loopY {};
    std::uint32_t legacyGauge = 0;
    std::array<bool, kSites> vacant_ {};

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
    // Gaps, in kelvin, for Temperature. Spinons: the ~10 K spin gap a single-crystal NMR
    // study reported in herbertsmithite's kagome planes (review ref. [304]). Visons: lower,
    // since herbertsmithite's m particles are thought to be anomalously cheap (ref. [302]).
    static constexpr double kSpinonGapK = 10.0;
    static constexpr double kVisonGapK = 2.0;

    struct Settings
    {
        double gapDb = -30.0;      // input level needed to break a singlet
        double exchangeHz = 2.0;   // J: how often the pairing moves (mean rate of moves)
        double latticeHz = 110.0;  // root pitch of the site chord
        double coherenceS = 1.5;   // T60 of the lines
        double temperatureK = 0.0; // thermal spinon/vison pairs (0 = the ground state)
        double visonHopHz = 0.0;   // how often visons move (0 = pinned where the pattern put them)
        int visons = 0;            // vison pattern (KagomeLattice::visonTargets)
        int sector = 0;            // topological sector: flux through the torus's holes
        int defects = 0;           // Zn-hole pattern (KagomeLattice::defectSites)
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
        appliedVisons = appliedSector = appliedDefects = 0; // a fresh lattice is pattern 0
        rng = 0x2545F491u;
        vwait = 0.0;
        activeC.fill(1.0);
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

        // 1b. Geometry: vison pattern / sector and Zn holes, when they change.
        if (s.visons != appliedVisons || s.sector != appliedSector)
        {
            lattice.setGauge(s.visons, s.sector);
            appliedVisons = s.visons;
            appliedSector = s.sector;
        }
        if (s.defects != appliedDefects)
        {
            lattice.setDefects(s.defects);
            appliedDefects = s.defects;
        }

        // 2. The lattice moves at random times, at a mean rate of J per second. Above
        //    T = 0, heat alone breaks singlets with weight exp(-gap/T).
        const double J = std::clamp(s.exchangeHz, 0.05, 100.0);
        const double T = std::max(0.0, s.temperatureK);
        if (! lattice.busy())
        {
            wait -= 1.0;
            if (wait <= 0.0)
            {
                const double ua = uniform(), ub = uniform();
                if (T > 0.0) lattice.startMove(envDb - s.gapDb, ua, ub, std::exp(-kSpinonGapK / T), uniform());
                else lattice.startMove(envDb - s.gapDb, ua, ub);
                wait = std::max(1.0, -std::log(1.0 - uniform()) * fs / J);
            }
        }

        // 2b. Visons move on their own clock (they're a separate particle, with their own
        //     dynamics); heat makes new pairs with weight exp(-2 gap_v / T).
        if (s.visonHopHz > 0.0)
        {
            vwait -= 1.0;
            if (vwait <= 0.0)
            {
                const double pCreate = T > 0.0 ? std::exp(-2.0 * kVisonGapK / T) : 0.0;
                lattice.visonMove(uniform(), uniform(), pCreate);
                vwait = std::max(1.0, -std::log(1.0 - uniform()) * fs / std::min(s.visonHopHz, 200.0));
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
            // Fewer magnetic sites ring quieter: keep the level, as sqrt(sites / magnetic sites).
            holeGain = std::sqrt((double) kSites / std::max(1, kSites - lattice.holes()));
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
            // A Zn hole is non-magnetic: its line fades out of the network.
            activeC[(size_t) i] += signSmooth * ((lattice.vacant(i) ? 0.0 : 1.0) - activeC[(size_t) i]);
            o[(size_t) i] *= activeC[(size_t) i];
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
            double w = v[(size_t) i] + activeC[(size_t) i] * inGain[(size_t) i] * inj[(size_t) i] * in;
            if (! std::isfinite(w)) w = 0.0;
            buf[(size_t) i][(size_t) writePos] = w;
            L += panL[(size_t) i] * o[(size_t) i];
            R += panR[(size_t) i] * o[(size_t) i];
        }
        if (++writePos >= bufLen) writePos = 0;
        // 1/sqrt(6) (half the sites per side), plus make-up for the high-frequency damping
        // the interpolated reads add on every pass (more passes at longer Coherence).
        const double norm = 0.40824829046386 * makeup * holeGain;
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
            uiVacant[(size_t) i].store(lattice.vacant(i));
        }
        unsigned f = 0;
        for (int h = 0; h < KagomeLattice::kHexes; ++h)
            if (lattice.flux(h) < 0) f |= 1u << h;
        uiFlux.store(f);
        uiWilson.store((lattice.wilson(0) < 0 ? 1 : 0) | (lattice.wilson(1) < 0 ? 2 : 0));
        uiBraids.store((int) lattice.braids());
        uiEnvDb.store((float) envDb);
    }
    int uiPartnerOf(int i) const { return uiPartner[(size_t) i].load(); }
    int uiPhaseOf(int i) const { return uiPhase[(size_t) i].load(); }
    float uiThetaOf(int i) const { return uiTheta[(size_t) i].load(); }
    int uiBraidCount() const { return uiBraids.load(); }
    float uiEnergyDb() const { return uiEnvDb.load(); }
    bool uiVacantAt(int i) const { return uiVacant[(size_t) i].load(); }
    bool uiVisonAt(int h) const { return (uiFlux.load() >> h) & 1u; }
    int uiSector() const { return uiWilson.load(); } // bit 0: flux through x hole, bit 1: y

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
    double env = 0.0, envDb = -180.0, wait = 0.0, vwait = 0.0, makeup = 1.0, holeGain = 1.0;
    std::array<double, kSites> activeC {};
    int appliedVisons = 0, appliedSector = 0, appliedDefects = 0;
    double envAtk = 0.1, envRel = 0.001, lenSmooth = 0.001, signSmooth = 0.001;

    std::array<std::atomic<std::int8_t>, kSites> uiPartner {}, uiPhase {};
    std::array<std::atomic<float>, kSites> uiTheta {};
    std::atomic<int> uiBraids { 0 };
    std::atomic<float> uiEnvDb { -180.f };
    std::array<std::atomic<bool>, kSites> uiVacant {};
    std::atomic<unsigned> uiFlux { 0b0110u };
    std::atomic<int> uiWilson { 0 };
};

} // namespace ssb
