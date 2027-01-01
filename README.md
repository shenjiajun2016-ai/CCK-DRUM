# CCK-Drum — Drum Tone Processor v1.0.0

A zero-latency drum tone processor for Logic Pro (AU) and Ableton
Live (VST3). Shape a drum's attack, body and tail, then push it
through a Drum Buss-style drive stage — and watch the result on a
scrolling aurora waveform display.

## What it does

| Control | What it does |
|---|---|
| **ATTACK** (-10…+10, default 0) | Scales the transient (onset) component. + makes the hit punchier, − softens it. |
| **BODY** (-10…+10, default 0) | Scales the drum's **body segment** — the part after the onset transient, before the decay tail (~15–120 ms after the hit). +10 lifts the body +10 dB (3.2×, clearly fatter), −10 shrinks it −20 dB (0.1×, clearly thinner). Plus a little 250 Hz presence (±3 dB). |
| **TAIL** (-10…+10, default 0) | Scales the sustain / decay tail. + makes the drum ring longer, − shortens it. |
| **SATURATION** SOFT / MEDIUM / HARD | Drive character (see below). Default SOFT. |
| **DRIVE** (0–100%, default 0%) | Pushes the signal into the shaper, Ableton Drum Buss style. Even light drive adds heavy colouration and harmonics — 25% is already clearly saturated. |
| **DRY/WET** (0–100%, default 100%) | Mixes the drive path only — dry = pre-saturation signal, wet = saturated. Never touches ATTACK / BODY / TAIL. |
| **iPHONE** (0–100%, default 0%) | Psychoacoustic bass for phone speakers: adds 2nd/3rd harmonics of the sub-bass (<120 Hz) in the ~150–800 Hz range, so a kick is audible on an iPhone speaker that cannot reproduce sub-bass. 0% = off. See below. |
| **INPUT** (-inf…+12 dB, default 0) | Input gain, before shaping. |
| **CLIP** (-12…0 dB, default 0) | Limiter ceiling. Turn down to -1 / -2 while watching the GR meter. |
| **OUTPUT** (-inf…+12 dB, default 0) | Output gain, after the limiter. |

**Drive characters** (Ableton Drum Buss):
- **SOFT** — gentle tanh waveshaping.
- **MEDIUM** — harder soft clipping (limiting-style).
- **HARD** — hard clipping with a low-frequency boost.

Drive controls the **pre-gain into the shaper** (0% = ×1, 100% =
+36 dB, steeper at the low end — 25% already pushes ~+12.7 dB);
the three types only change the shaping curve and Hard's
bass boost. All three curves are **asymmetric** (a small even-
harmonic term), so the spectrum grows 2nd-harmonic content and
the sound gets fat, not just clipped. A loudness-compensation
stage after the shaper (RMS followers + asymmetric makeup)
keeps the level steady, so the sound does not get louder or
quieter as drive increases. Measured (0.5-amplitude 1 kHz
sine): drive 25% Soft has 16× the harmonic energy of v1.0;
drive 100% peaks stay below 1.0.

**iPHONE — psychoacoustic bass:** iPhone speakers cannot
reproduce below ~150 Hz, so a kick's 55 Hz fundamental is
inaudible on a phone. The iPHONE knob (bottom right, green)
synthesises the 2nd (110 Hz) and 3rd (165 Hz) harmonics of the
<120 Hz low band and adds them in the ~150–800 Hz range, where
a phone speaker *can* reproduce them — the ear then hears the
kick's pitch (missing-fundamental effect). The harmonics are
generated from the low band's own amplitude, so the 55 Hz
fundamental is never boosted (a plain low EQ boost would be
useless on a phone). Measured (55 Hz sine, 0.5 amplitude):
iPHONE 100% leaves 55 Hz at 0.99× while 110 Hz rises 10× and
165 Hz rises 34× in amplitude.

**Signal chain:** INPUT → transient shaping (ATTACK / BODY / TAIL)
→ saturation (DRIVE) → DRY/WET mix → iPHONE bass → CLIP limiter
→ OUTPUT. Zero latency (0 samples), bit-identical bypass.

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
165 checks, all passing (transient gains, BODY segment gain on a
synthetic kick, drive curves and harmonics at 0/25/50/100%,
loudness compensation, limiter, iPHONE harmonics, waveform
helpers, starfield, aurora gradient).

## Version history

- **v1.0.0** (2027-01-01): first release. ATTACK / BODY / TAIL,
  SOFT / MEDIUM / HARD drive, DRY/WET, CLIP limiter with GR meter,
  aurora scrolling waveform, animated starfield.
