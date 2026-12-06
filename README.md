# CrystalShift: SSB crystal-filter frequency shifter (AU / VST3 / Standalone)

Everything runs at audio rate on complex (analytic) signals, so there is no MHz IF stage.

```
x + fb·y[n-1] → Hilbert (Niemitalo all-pass pair) → z
  → crystal ladder: N × [ BVD series-resonance pole · C0 parallel-resonance notch ]  (complex, one-sided)
  → mixer: Re(w·e^{jφ}) for USB, Re(conj(w)·e^{jφ}) for LSB, with optional diode-ring saturation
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
| Poles | 4–8 | number of crystals |
| Ripple | 0–3 dB | 0 = Butterworth |
| Sideband | USB / LSB | |
| Drive | 0–30 dB | 0 = exactly linear |
| Feedback | ±95 % | barberpole |
| Nuke | on / off | 1176 "all buttons in" mode on the wet signal (see below) |
| Mix, Output | | |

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

The build copies the plugins to `~/Library/Audio/Plug-Ins/{Components,VST3}`. To uninstall, delete `CrystalShift.component` and `CrystalShift.vst3` from those folders.

## Known limits
* The mixer saturation is not oversampled, so high Drive with high Detune will alias a little.
* Below ~20 Hz at 44.1/48 kHz (~40 Hz at 96 kHz) the Hilbert quadrature degrades. This only matters in the widest Bandwidth settings.
