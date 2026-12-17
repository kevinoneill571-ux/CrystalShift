# CrystalShift: SSB crystal-filter frequency shifter (AU / VST3 / Standalone)

Everything runs at audio rate on complex (analytic) signals, so there is no MHz IF stage.

```
x + fb·y[n-1] → Hilbert (Niemitalo all-pass pair) → z
  → crystal ladder: N × [ BVD series-resonance pole · C0 parallel-resonance notch ]  (complex, one-sided)
    + spurious modes (Spurs) → time crystal (phase halved: a sub-octave)
  → mixer: Re(w·e^{jφ}) for USB, Re(conj(w)·e^{jφ}) for LSB, with optional diode-ring saturation
    (Zeeman splits the carrier into a multiplet; Mode Hop triples the shift on loud input)
  → spin liquid (herbertsmithite's kagome lattice; off unless Liquid > 0)
  → dry/wet → out
```

All the DSP is in `Source/SSBCore.h`, a header-only file with no dependencies.

* **Hilbert:** Niemitalo's 4+4 second-order all-passes, with a one-sample delay on the A chain. His table lists *a*, and each stage uses *a²*. Phase error is ≤0.7°, the image sits around −45 dB, and there is zero latency.
* **Crystal filter:** a Butterworth or Chebyshev-I low-pass prototype with cutoff BW/2 (bilinear, pre-warped). Its poles are *rotated* by e^{jω0} rather than run through the usual LP→BP transform, which keeps the filter one-sided: it passes +f and rejects −f. Each crystal also gets a C0 notch (a unit-circle zero with a pole just inside it), staggered above the passband. The result is a steep, lopsided upper skirt with stop-band bounce, which is what a lower-sideband ladder filter looks like.
* **LSB** conjugates the filtered signal and moves the carrier to `lo + hi`, so the band is mirrored onto itself (inverted speech). Switching USB/LSB crossfades over about 20 ms.
* **Feedback** is taken before the drive makeup gain and soft-limited, so loop gain stays ≤ |fb|. It cannot run away.

| Control | Range | Notes |
|---|---|---|
| Detune | ±1 kHz (finer near 0) | the core effect |
| Spread | 0–50 Hz | L gets −spread, R gets +spread, for stereo width |
| Bandwidth | 250 Hz – 20 kHz | ≤3 k: passband starts at 300 Hz; ≤~800 Hz: centred on a 700 Hz CW pitch; wide: low edge slides to ~30 Hz |
| IF Shift | ±1 kHz | moves the passband (passband tuning) |
| Poles | 4–8 | number of crystals: more = sharper top edge, less leftover opposite-direction shift. The crystal-type presets never change it |
| Ripple | 0–3 dB | 0 = Butterworth |
| Sideband | USB / LSB | |
| Drive | 0–30 dB | 0 = exactly linear |
| Feedback | ±95 % | barberpole |
| Nuke | on / off | 1176 "all buttons in" mode on the wet signal (see below) |
| Color | 0–100 % | band-focused analog saturation (0 = off) |
| Color Band | Lows / Low-Mids / Highs | which band gets saturated; the rest passes clean |
| Comp | 0–100 % | compressor: threshold −6 → −36 dBFS, auto make-up (0 = off) |
| Ratio | 2:1 / 4:1 / 8:1 / 20:1 | compressor ratio |
| Wah | 0–100 % | auto-wah depth (0 = off) |
| Wah Rate | 0.1–8 Hz | speed of the rocking-foot LFO; playing harder also opens the pedal |
| Spurs | 0–100 % | spurious crystal modes: narrow ghost passbands above the band (0 = off). See "Quantum" below |
| Mode Hop | 0–100 % | loud input jumps the shift to 3 × Detune (0 = off; higher = hops at lower levels) |
| Field | 0–400 Hz | Zeeman splitting of the carrier (0 = off) |
| Time Xtal | 0–100 % | time crystal: blends to the period-doubled (sub-octave) signal (0 = off) |
| Melt | 0–100 % | random phase slips of the time crystal (needs Time Xtal) |
| Liquid | 0–100 % | spin liquid amount (0 = off). See "Spin liquid" below |
| Gap | −60 – 0 dB | input level needed to break a singlet |
| Exchange J | 0.5–40 Hz | mean rate the pairing moves (singlets resonate, spinons hop) |
| Lattice | 30 Hz – 1 kHz | root pitch of the 12 copper sites |
| Coherence | 0.1–10 s | how long the lattice rings (T60) |
| Temp | 0–40 K | heat: singlets break on their own and vison pairs appear, even in silence |
| Vison Hop | 0–8 Hz | how often visons move (0 = pinned) |
| Visons | Pair, None, Row, Column, Crystal, Wide | which hexagons hold visons |
| Sector | Home, Twist x, Twist y, Twist xy | topological sector: gauge flux through the torus's holes |
| Zn Defects | None, Pair, Triangle, Line, Sublattice, Cluster | copper sites replaced by non-magnetic zinc |
| Arrangement | menu under SPIN LIQUID | presets for the spin liquid only (see below) |
| Mix, Output | | |

### Low cut (right-hand panel)
An output high-pass that is completely separate from everything else. It comes after Mix and Output, followed only by the hi cut.
- **Off by default.** The ON/OFF button engages it at the knob's current setting, which starts at 0 Hz, where it's exactly transparent.
- **The big knob** sweeps it from 0 Hz to 1 kHz (24 dB/oct Butterworth: −3 dB at the set frequency). Double-click to return to 0 Hz.
- **Turning it off** only bypasses the filter. Every other control, and the knob position, stays as you left it. Switching crossfades over about 10 ms, so it never clicks.
- **Presets:** only **Amethyst** switches it on, at 800 Hz, just above the bottom of its shifted band (about 636 Hz). Every other preset sets it off.

### Hi cut (right-hand panel, below the low cut)
An output low-pass, the mirror of the low cut and the very last thing in the chain.
- **Off by default, on every preset.** The ON/OFF button engages it at the knob's current setting, which starts fully up at 20 kHz, where it's exactly transparent (the cut fades in between 20 and 16 kHz).
- **The big knob** sweeps it from 20 kHz down to 500 Hz (24 dB/oct Butterworth: −3 dB at the set frequency). Double-click to return to 20 kHz.
- **Turning it off** only bypasses the filter, with the same 10 ms crossfade as the low cut.
- **Output filters graph:** between the two knobs, one curve shows the low cut and hi cut together.

### LFOs
Two modulators along the bottom of the window, modelled on Ableton Live's LFO device. Each one has an **on/off switch** (the **LFO 1** / **LFO 2** button) and a **MAP** button that picks the control it modulates. Both start **off** with Target **OFF**.

- **Off folds the lane away** into a slim bar that shows where the LFO points, and the window shrinks to match. An LFO that is off modulates nothing, whatever its target and depth, but it keeps every setting.
- **Click a folded bar** (or its LFO button) to switch it on: the lane opens with all its controls and the window grows. Click the LFO button again to switch it off and fold it.
- Sessions saved before the switches existed open with an LFO **on** if it had a target, so they sound the same.

| Control | What it does |
|---|---|
| Map | press **MAP**, then click the control this LFO should modulate. The window dims, and every control you can map lights up in the LFO's colour. That covers every knob, menu and button in the plug-in, plus the other LFO's Rate and Depth. The exceptions are the crystal presets, the LFOs' own controls, and the spin liquid's geometry menus (Visons, Sector, Zn Defects, Arrangement), because swapping a geometry rebuilds the lattice. Esc, MAP again, or a click anywhere else cancels. A mapped control wears a small badge with the LFO's number, and **×** next to the target name clears it back to OFF. The lane title shows the current target. (The Target is still an automatable parameter, so saved sessions and host automation keep working.) |
| Waveform | Sine, Up, Down, Triangle, Square, Random (sample & hold), Bin (random ±1), Stray (smooth random), Glider (holds, then glides to the next random value) |
| Bipolar / Unipolar | moves the target both ways around its knob value, or upward only |
| Sync | Rate in Hz (0.01–40) or tempo-synced (8 bars … 1/32, with dotted and triplet values). While the host plays, synced LFOs lock to the song position |
| Hold | freezes the output at its current value |
| R | Retrigger: restarts the cycle from the Phase position |
| Shape | skews the cycle (pulse width for Square); no effect on the random waves |
| Steps | turns the wave into a 2–24 step staircase (Off below 2; no effect on Square/Random/Bin) |
| Depth | modulation amount. **Default 0, so the LFOs are silent until you turn this up** |
| Offset | shifts the modulation centre up or down |
| Phase | start position in the cycle |
| Jitter | adds randomness |
| Smooth | slews sharp edges (up to half a cycle); a 2 ms floor keeps square waves click-free |

- **How modulation works:** like Ableton's mapping, it happens in knob space. At 100 % Depth the LFO swings the target across its whole knob range around wherever you set the knob, and stops at the ends. With Unipolar it only moves upward from the knob.
- **Stepped controls glide where they can.** Sideband and Nuke crossfade, Color Band blends neighbouring bands, and Ratio slides between 2:1 → 4:1 → 8:1 → 20:1. Poles steps between 4 and 8. Low Cut and Hi Cut, the on/off switches, flip at the halfway point and fades in and out over 10 ms.
- **The knobs don't move.** Modulation is added on top of what you set, so turning the LFO OFF returns exactly to your sound.
- **Both LFOs on one target add together.** Pointing one LFO at the other's Rate or Depth gives you modulated modulation.
- You only hear some targets when their stage is on. For example, Color Band needs Color above 0, Ratio needs Comp, Wah Rate needs Wah, Low Cut Freq needs the low cut, Hi Cut Freq needs the hi cut, and the spin-liquid knobs (Gap, Exchange J, Lattice, Coherence, Temp, Vison Hop) need Liquid above 0.
- The waveform display shows the modulation as it's applied (Depth, Offset, Polarity), and the dot shows the live output.
- The crystal-type presets leave both LFOs at their defaults (Target OFF, Depth 0).

### Crystal types (sidebar presets)
Each preset starts from the defaults and changes a few controls. "edited" appears once you move a knob away from the preset's value.

The filter numbers come from the real crystals:

- **Shift = colour.** A crystal's colour is a light resonance. Impurity atoms in it absorb some light frequencies, for example iron in amethyst absorbs green-yellow around 545 nm, and the rest gets through. The centre of the light each crystal passes is moved down 38 octaves into the audio range, and the shift is how far it lands from clear quartz (white light, centred at 529 nm): `shift = (c/λ − c/529.2 nm) / 2³⁸`. Violet light is higher-frequency than red, so amethyst shifts up and the red stones shift down.
- **Poles are yours.** The presets never touch the **Poles** knob: pick 4–8 and it stays put when you switch crystals (and moving it doesn't mark a preset "edited"). More poles give a sharper top edge and less of the faint opposite-direction shift. At Garnet's settings, 300 Hz above the band is −25 dB at 4 poles and −40 dB at 8, and the leftover opposite-direction shift is −24 dB at 4 poles and −48 dB at 8.
- **Ripple = regularity.** Cubic garnet is the most symmetric crystal here, so it gets 0 dB (maximally flat). Amethyst is usually twinned, so it gets 0.8 dB. Petrified wood has no crystal order, so it gets 1.5 dB.
- **IF Shift** lifts the passband just enough that the bottom of the shifted band stays above about 90 Hz, so big downward shifts don't fold back through 0 Hz.

| Crystal | Light it passes | Shift | Filter | Character |
|---|---|---|---|---|
| Quartz | all of it (clear) | 0 Hz | 0.5 dB ripple | the defaults: clean SSB filter, no colour |
| Amethyst | violet, 425 nm | +505 Hz | twinned → 0.8 dB ripple, 6 kHz wide | 3 dB mixer drive, 55 % Color on Highs, 3 Hz spread, low cut on at 800 Hz |
| Smokey | brown, 590 nm | −213 Hz | 3 kHz wide | 45 % Color on Low-Mids, 4 dB drive, Comp 50 % at 4:1, 12 % feedback |
| Garnet | red, 650 nm | −383 Hz | 0 dB ripple, passband +180 Hz | 60 % Color on Lows |
| Petrified Wood | deep red (hematite), 750 nm | −607 Hz | 1.5 dB ripple, passband +450 Hz | 70 % Color on Lows, Nuke on, Wah 80 % at 1.2 Hz, −4 dB out |
| Herbertsmithite | blue-green (Cu²⁺ absorbs red), 500 nm | +120 Hz | 0.6 dB ripple, 4.5 kHz wide | the spin liquid: Liquid 70 %, Gap −42 dB, Exchange J 14.4 Hz, Lattice 110 Hz, Coherence 3 s, 2 Hz spread |

Sources for the colours: amethyst's iron band at 545 nm ([Sci. Reports 2020](https://www.nature.com/articles/s41598-020-71786-1.pdf), [GIA](https://www.gia.edu/articles/spring-2015-gemnews-amethyst-morocco-update)); smoky quartz's aluminium centre absorbing blue around 430 nm ([Mineralogical Magazine](https://rruff.info/doclib/MinMag/Volume_41/41-319-301.pdf)); almandine garnet's iron bands at 504, 520 and 573 nm ([Almandine](https://en.wikipedia.org/wiki/Almandine)); hematite's red window near 750 nm ([Clays and Clay Minerals](https://www.cambridge.org/core/journals/clays-and-clay-minerals/article/visible-diffuse-reflectance-spectrum-in-relation-to-the-color-and-crystal-properties-of-hematite/A3612620C82A7BBE41D2F429A5316398)). Where each window's centre sits, and the 38-octave transposition, are my choices: picked so the shifts land in a musical range.

Wet-path order: Spin liquid → Color → Comp → Wah → Nuke, then Mix → Output → Low cut → Hi cut. All of it sits after the feedback tap, so none of it can destabilise the feedback loop.

### Quantum (crystal modes, Zeeman, time crystal)
Five knobs in one row, all **off at 0**. At 0 the output is bit-identical to not having them, and every preset leaves them at 0. Each one can be an LFO target.

- **Spurs** (crystal physics): a real AT-cut quartz crystal has weaker *anharmonic* resonances just above its main one, which make unwanted little passbands. This adds three, each 6 Hz wide, at the top of the band + 40 Hz + 0.21, 0.47 and 0.83 × Bandwidth, at −6, −9 and −12 dB at 100 %. They're fed from the ladder's input, so sound at those frequencies rings through as faint, ghostly extra shifted copies. The response graph shows them. When the band is very wide the spurs land above 0.45 × sample rate and are left out.
- **Mode Hop** (crystal physics): an overtone crystal driven too hard can jump from its fundamental to its 3rd overtone. When the input passes a threshold (−6 dB at the lowest setting, −42 dB at 100 %), the shift jumps to **3 × (Detune ± Spread)** in about 3 ms. It falls back over about 40 ms once the level drops 6 dB below the threshold. The phase stays continuous, so it never clicks. With Detune and Spread at 0 there's nothing to multiply, so the knob is dimmed.
- **Field** (anomalous Zeeman effect): a magnetic field splits a spectral line into several. Here it splits the *shift*, using the pattern of sodium's D2 line: π lines at ±⅓ Field (weight 2 each), and σ lines at ±1 and ±5⁄3 Field (weights 1 and 3). The centre line disappears, as it does in the real D2 pattern. σ+ and σ− light is circularly polarised in opposite directions, so **L hears the π lines plus σ+, and R the π lines plus σ−**. Mono gets the whole pattern. Low fields swirl, and high fields spread into a chord of shifts. The lines are a complex multiplier on the mixer input, so it costs almost nothing.
- **Time Xtal** (discrete time crystal): a time crystal responds at **half** the rate it is driven at, and stays locked there. The stage tracks the analytic signal's unwrapped phase θ and outputs |w|·e^{jθ/2}. That is period doubling: a 1 kHz tone comes out at 500 Hz, before the mixer shifts it. θ/2 and θ/2 + π are the crystal's two degenerate states. It's inside the feedback loop, so feedback plus Time Xtal walks downward an octave on every pass. On a chord (polyphonic input) it warbles like an analog octaver.
- **Melt**: heat or disorder melts a time crystal. Melt adds random slips between the two states (up to 12 per second at 100 %), each one a 3 ms crossfade, so it breaks up without clicking.

### Spin liquid (Herbertsmithite)
Herbertsmithite, ZnCu₃(OH)₆Cl₂, is a green copper mineral and the best-known candidate **quantum spin liquid**. Its Cu²⁺ ions (spin ½, magnetic) sit in flat kagome layers of corner-sharing triangles, kept apart by non-magnetic Zn²⁺. On a triangle, neighbouring spins can't all point opposite ways, so they never order. Instead they pair into entangled **singlets**, and the ground state is a superposition of all the ways to pair them up. This stage follows that picture. The **input sound is the energy**, and what you hear is the entanglement it leaves behind.

- **The lattice:** 12 copper sites on a kagome lattice, wrapped on a torus (2 × 2 unit cells: 24 bonds, 4 hexagons, 8 triangles). Each site is a tuned delay line. The sites form a chord on the **Lattice** root: a major triad per unit cell (1, 5/4, 3/2), with the cells stacked at 1, 3/2, 2 and 3.
- **Singlets:** two paired sites are mixed by a 45° rotation, so their energy keeps trading back and forth. The pairing never sits still: about **Exchange J** times a second, at random (Poisson) times, an alternating six-site loop flips its pairs. This is Anderson's resonating valence bond liquid.
- **Energy breaks singlets:** when the dry input's envelope rises above the **Gap**, a pair breaks into two **spinons**: unpaired sites that ring at their own pitch. Up to four exist at once. A spinon hops by stealing a neighbour's partner: spinon at *s*, neighbour *n* paired with *m*, so *s* pairs with *n* and the spinon lands on *m*. The ions never move, only the pattern, so the spinon is an emergent particle, and you hear its note move around the chord.
- **Visons and braiding:** a Z₂ gauge field on the bonds puts flux −1 through two hexagons: the **visons** (shaded in the lattice view). A spinon's path picks up the gauge sign of every bond it crosses, so carrying it once around a vison multiplies its phase by −1, while a loop around an empty hexagon gives +1. That is the mutual-semion statistics of a Z₂ spin liquid, and the tests check it. The phase sets the polarity of the spinon's comb: −1 resonates at odd half-harmonics, so **a braided spinon drops an octave and turns hollow**. Moving one particle around another changes it.
- **Healing:** when the input drops below the gap, spinons that meet pair up again, and the lattice returns to a pure singlet liquid.
- **Stable by construction:** the feedback matrix is always rotations on disjoint pairs times a per-line gain below 1. Every rotation and polarity change ramps over ≤ 20 ms, so nothing clicks. Liquid at 0 skips the stage completely, so the output is bit-identical to having no stage at all.
- **Lattice view** (top right): copper sites, singlets in green (brightness follows the pair's rotation), spinons glowing teal (magenta once a braid has flipped them), visons as shaded hexagons, and zinc holes as hollow grey rings. The torus repeats like the real crystal, so you see several copies of it. The line underneath counts spinons, visons and braids so far, says whether the input is above the gap, and shows **W**, the sign of the flux through each of the torus's two holes.

#### Geometry, heat and the topological sector
These follow Savary & Balents, *Quantum spin liquids: a review* (Rep. Prog. Phys. 80, 016502, 2017). DMRG work puts the kagome antiferromagnet in the **Z₂ (toric-code) class** (§6.4.2), and the controls below are that class's ingredients (section numbers are the review's):
- **Visons** (§2.1): visons are the toric code's *m* particles. They sit on hexagons, and they only come in pairs: on a closed torus the product of every hexagon's flux is +1. Each pattern is solved for exactly, as a gauge field with those fluxes and +1 through every triangle. *Pair* is the original layout. *Row*, *Column* and *Wide* place the pair along each lattice direction. *Crystal* puts one in every hexagon, so every small loop flips a spinon. *None* is a clean RVB liquid where nothing braids.
- **Sector** (§2.1): on a torus a Z₂ liquid has **four ground states** that no local measurement can tell apart, labelled by the flux through the torus's two holes. A spinon only hears it when it laps the whole crystal, and then it flips. Each Twist setting flips that flux relative to the vison pattern's own home sector.
- **Vison Hop**: visons get their own clock. A move flips two bonds of a triangle: a vison hops to the next hexagon, two that meet annihilate (*m × m = 1*), and one that laps the torus changes the sector. That last one is exactly how the review derives the fourfold degeneracy.
- **Temp** (§2.6): a spin liquid has no sharp transition above zero temperature, only a crossover into a dilute gas of thermally made quasiparticles. On every move, heat breaks a singlet with weight exp(−Δₛ/T), Δₛ = 10 K. That is the spin gap a single-crystal NMR study reported in herbertsmithite's kagome planes (§7.3.4). Vison pairs appear with weight exp(−2Δᵥ/T), where Δᵥ = 2 K is set lower because herbertsmithite's *m* particles are thought to be anomalously cheap and slow (§7.3.4). New visons need Vison Hop above 0.
- **Zn Defects** (§7.3.4): real herbertsmithite has Cu/Zn site disorder. 5–10 % of the zinc sites between the layers hold copper, and how much zinc sits *in* the kagome planes is debated. This control models the in-plane kind. A zinc hole is non-magnetic: its line fades out and it leaves the pairing. The level stays put. With an **odd** number of holes the spins can't all pair, so one spinon roams forever, even in silence (*Triangle*, *Cluster*). *Line* is a ring of holes that wraps the torus and cuts it: spinons can no longer circle the visons.
- **Arrangements** (menu under SPIN LIQUID): geometric presets that set only these five controls, and wake Liquid to 70 % if it is off. The menu shows the arrangement the controls match, and the tooltip says what it is. They are: Vison pair, Clean RVB, Vison row, Vison column, Wide pair, Vison crystal, Twisted torus, Wandering visons, Lone spinon, Zn cluster, Zn pair, Cut torus, Diluted sublattice, Warm (8 K), Crossover (30 K) and Lab sample (50 mK).
- All defaults (Pair, Home, None, 0 K, 0 Hz) reproduce the earlier model sample for sample.

Where the Herbertsmithite numbers come from:
- **Shift:** the colour rule above. Cu²⁺ absorbs red, so the window sits in the blue-green, centred at about 500 nm, which gives +120 Hz.
- **Exchange J:** herbertsmithite's spins couple with J ≈ 190 K ≈ 3.96 THz. Moved down the same 38 octaves as the colours, that is **14.4 Hz**.
- **Gap −42 dB:** herbertsmithite's spin gap is tiny (perhaps zero), so a little energy breaks singlets.
- **Ripple 0.6 dB:** the kagome layers are well ordered, but 5–10 % of the zinc sites hold a stray copper.
- Lattice (110 Hz) and Coherence (3 s) are musical choices, not measurements.

Honest limits: the lattice topology, the gauge field, the sectors and the braiding phase are computed exactly. The 12-site torus is tiny: every hexagon neighbours every other, so the vison patterns differ in direction rather than distance. The gaps are fixed to herbertsmithite-like values, and the temperature dynamics is a simple Boltzmann-weighted move rule, not a full thermal simulation. Mapping the phase to comb polarity, and the pairs to delay-line rotations, is the sonification. A real Z₂ phase only shows up in interference, and whether herbertsmithite's liquid is gapped Z₂ or gapless is still an open question.

### Nuke
Pressing every ratio button on an 1176 shifts the FET bias. This mode copies the results:
- **Over-compression:** the slope is 1.12, so above threshold the output gets *quieter* as the input gets louder.
- **Attack:** about 0.8 ms, so a crack of each transient gets through.
- **Two-stage release:** 60 ms gives the pumping, 250 ms holds the level down.
- **Makeup and grit:** +20 dB of makeup gain, then an asymmetric FET-style soft clip.

It's stereo-linked and placed after the feedback tap, so it can't push the feedback loop into self-oscillation. What it does do is pull crystal ringing and feedback tails up to the same level as the hits. Engaging it fades in over about 20 ms.

## Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release   # add -DJUCE_DIR=/path/to/JUCE to use a local checkout
cmake --build build
./build/test_core   # offline DSP checks
```

The output Low Cut and Hi Cut come from [KobDSP](https://github.com/kevinoneill571-ux/KobDSP), a header-only DSP library shared by these plug-ins. CMake uses a `KobDSP` checkout next to this folder if there is one (or `-DKOBDSP_DIR=/path/to/KobDSP`), and otherwise downloads it.

The build copies the plugins to `~/Library/Audio/Plug-Ins/{Components,VST3}`. To uninstall, delete `CrystalShift.component` and `CrystalShift.vst3` from those folders.

## Known limits
* The mixer saturation is not oversampled, so high Drive with high Detune will alias a little.
* Below ~20 Hz at 44.1/48 kHz (~40 Hz at 96 kHz) the Hilbert quadrature degrades. This only matters in the widest Bandwidth settings.

## License
CrystalShift's own source code is released under the [MIT License](LICENSE): use it, change it, ship it, sell it. Just keep the copyright notice.

The plugin is built with [JUCE](https://juce.com), which has its own license. JUCE isn't in this repository; CMake downloads it at build time. If you **distribute built plugins**, you need to follow JUCE's terms: either release them under the AGPLv3 or hold a JUCE commercial license. The DSP core (`Source/SSBCore.h`, `ToneStages.h`, `Modulation.h`, plus KobDSP, also MIT) doesn't depend on JUCE, so you can reuse it anywhere under MIT alone.
