# CCK-Drum — Drum Tone Processor v1.0.0

A zero-latency drum tone processor for Logic Pro (AU) and Ableton
Live (VST3). Shape a drum's attack, body and tail, then push it
through a Drum Buss-style drive stage — and watch the result on a
scrolling aurora waveform display.

## What it does

| Control | What it does |
|---|---|
| **ATTACK** (-10…+10, default 0) | Scales the transient (onset) component. + makes the hit punchier, − softens it. |
| **BODY** (-10…+10, default 0) | Low-mid presence, ~250 Hz peaking EQ, ±6 dB. |
| **TAIL** (-10…+10, default 0) | Scales the sustain / decay tail. + makes the drum ring longer, − shortens it. |
| **SATURATION** SOFT / MEDIUM / HARD | Drive character (see below). Default SOFT. |
| **DRIVE** (0–100%, default 0%) | Pushes the signal into the shaper, Ableton Drum Buss style. 0% is almost clean, 100% is pushed hard. |
| **DRY/WET** (0–100%, default 100%) | Mixes the drive path only — dry = pre-saturation signal, wet = saturated. Never touches ATTACK / BODY / TAIL. |
| **INPUT** (-inf…+12 dB, default 0) | Input gain, before shaping. |
| **CLIP** (-12…0 dB, default 0) | Limiter ceiling. Turn down to -1 / -2 while watching the GR meter. |
| **OUTPUT** (-inf…+12 dB, default 0) | Output gain, after the limiter. |

**Drive characters** (Ableton Drum Buss):
- **SOFT** — gentle tanh waveshaping.
- **MEDIUM** — harder soft clipping (limiting-style).
- **HARD** — hard clipping with a low-frequency boost.

Drive controls the **pre-gain into the shaper** (0% = ×1, 100% =
+24 dB); the three types only change the shaping curve and Hard's
bass boost. A loudness-compensation stage after the shaper (RMS
followers + asymmetric makeup) keeps the level steady, so the sound
does not get louder or quieter as drive increases.

**Signal chain:** INPUT → transient shaping (ATTACK / BODY / TAIL)
→ saturation (DRIVE) → DRY/WET mix → CLIP limiter → OUTPUT.
Zero latency (0 samples), bit-identical bypass.

## Display

- Scrolling waveform of the **processed output** (newest at the
  right, moving left — never a triggered/transient snapshot),
  colourful gradient green → cyan → violet, dB grid, 120 Hz.
- **WINDOW** 0.5 / 1 / 2 / 5 s (default 1 s), **ZOOM** 0.25x / 0.5x /
  1x / 2x / 5x / 10x (default 2x), **FREEZE** button, top right.
- Right-side meters: INPUT / OUTPUT peak + CLIP **GR** (how many dB
  the limiter cut). Colours: white below -6 dB, yellow -6…0 dB,
  red on clipping.
- Aurora background with animated starfield (twinkling, drifting
  stars, occasional meteor).
- **CCK-DRUM** brand at the bottom centre — click it for
  Version 1.0.0 / Author: CHUCKH.
- **BYPASS** switch, top right — bit-identical passthrough.

## Build (macOS, cloud)

The project builds in GitHub Actions (`.github/workflows/`) on
`macos-latest`: CMake + JUCE 8, Universal Binary (x86_64 + arm64),
AU + VST3, `auval` check, artifact **CCK-Drum-macOS-Universal**.

Local build (Command Line Tools + CMake are enough, full Xcode is
not required):
```
cmake -G "Unix Makefiles" -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

## Install

- `CCK-Drum.component` → `~/Library/Audio/Plug-Ins/Components/` (Logic, AU)
- `CCK-Drum.vst3` → `~/Library/Audio/Plug-Ins/VST3/` (Ableton)

Restart the DAW afterwards (Ableton: Settings → Plug-ins → Rescan).
If macOS says the developer cannot be verified: System Settings →
Privacy & Security → Allow Anyway.

## Tests

DSP logic is pure functions in `Source/AnalyserData.h`, tested
without JUCE:
```
g++ -std=c++17 -I Source tests/test_dsp.cpp -o /tmp/test_drum && /tmp/test_drum
```
122 checks, all passing (transient gains, BODY EQ, drive curves at
0/50/100%, loudness compensation, limiter, waveform helpers,
starfield, aurora gradient).

## Version history

- **v1.0.0** (2027-01-01): first release. ATTACK / BODY / TAIL,
  SOFT / MEDIUM / HARD drive, DRY/WET, CLIP limiter with GR meter,
  aurora scrolling waveform, animated starfield.
