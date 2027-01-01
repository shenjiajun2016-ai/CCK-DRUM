# CCK-Drum v1 UI Design (LOCKED 2027-01-01)

Locked by the user on 2027-01-01 from **option 10 (aurora)** plus
the 20:22 / 20:35 / 20:38 refinements. Do not reopen the choice;
build from this.

## Final mockup

`ui-options/media-generation-redesign-this-audio-plugin-ui-0-6630fd5f-9488-427a-9b5a-bdf804f81a53.webp`
— aurora, top waveform with WINDOW/ZOOM/FREEZE, ATTACK cyan /
BODY amber / TAIL magenta knobs, SATURATION group with
SOFT/MEDIUM/HARD + DRIVE + DRY/WET, right column INPUT/CLIP/OUTPUT,
IN/OUT/CLIP GR meters, single BYPASS top-right, brand bottom centre.

## Layout (1100 × 640, resizable, min 880 × 520)

```
+--------------------------------------------------------------+
|  CCK-DRUM  (brand moved to bottom centre in v1)   [BYPASS]  |
|  +--------------------------------------------------------+  |
|  | scrolling waveform (green→cyan→violet)                 |  |
|  | WINDOW [1 s] ZOOM [2x] [FREEZE]            (top right)  |  |
|  | dB grid 0/-6/-12/-24/-48, red 0 dBFS line              |  |
|  +--------------------------------------------------------+  |
|  [ATTACK]  [BODY]  [TAIL]   | SATURATION box | INPUT  | IN  |
|   cyan      amber   magenta | SOFT MED HARD  | CLIP   | OUT |
|  -10..+10   -10..+10 -10..+10| DRIVE  DRY/WET | OUTPUT | GR  |
|                              |                | [iPHONE]|     |
|                    CCK-DRUM (bottom centre, clickable)     |
+--------------------------------------------------------------+
```

## Rules that came from the user

- **Three big knobs**: rotate left = decrease, right = increase.
  Readouts are plain bipolar numbers with a sign (+2.4, -3.0) —
  **no ms/dB units** anywhere on the knobs.
- **SATURATION boxed as one group**: SOFT / MEDIUM / HARD buttons
  + round DRIVE knob + DRY/WET knob. Default DRIVE + Soft.
  DRY/WET only mixes the drive path, never the three big knobs.
- **MIX is DRY/WET** (not a separate MIX control).
- **INPUT added above OUTPUT** in the right column.
- **MODE is replaced by CLIP** (limiter, default 0 dB).
- **Clip/GR meter** next to the right level meters, showing how
  much the limiter cut — adjust CLIP down -1/-2 while watching
  the output.
- **Waveform display uses the CCK-Waveform style** (scrolling,
  not triggered), with WINDOW/ZOOM controls (including 5x etc.)
  plus FREEZE at the top right of the display.
- **No DRY/WET box in the right column** — the DRY/WET knob next
  to DRIVE is the one that controls drive. Right column is
  INPUT / CLIP / OUTPUT only.
- **Only ONE button next to BYPASS** — the BYPASS switch alone,
  no extra button beside it.

## Colours (aurora)

- Background: deep dark blue-purple gradient with BRIGHT
  saturated aurora ribbons (green / cyan / violet / pink, plus
  teal and fuchsia washes, centre alpha 0.6–0.9 with a brighter
  core). The aurora must stay clearly visible on a real monitor
  — v1's ~16% alpha ribbons were invisible, which is why the
  installed plugin looked almost black. Readability comes from
  the dark opaque controls on top, never from dimming the aurora.
- Stars: ~140, white/pale-cyan, twinkling (0.2–0.6 Hz) and slowly
  drifting; an occasional meteor streaks across (~every 4 s).
- Waveform: gradient green → cyan → violet along the amplitude,
  drawn bright (5 px halo at 0.5 alpha + 1.5 px core at full
  alpha) so it glows like the reference; a single mono-sum
  `(L+R)/2` waveform of the processed output (no L/R split in
  v1). dB labels are anti-collision spaced (min 16 px apart;
  a label that would overlap the previous one is skipped —
  at 1x zoom -24 dB and -48 dB sit only ~4 px apart).
- Knobs: ATTACK cyan `#4DD0E1`, BODY amber `#FFB74D`, TAIL
  magenta `#E040FB`; DRIVE violet `#9B5CFF`; DRY/WET teal.
- Text: white `#F2F5FA`, muted `#9AA7B8`. All English, no Chinese.
- Meters: white below -6 dB, yellow -6…0 dB, red on clipping
  (same habit as CCK-Waveform).

## Controls and parameters (APVTS)

| Parameter | ID | Type | Range / choices | Default |
|---|---|---|---|---|
| ATTACK | `attack` | Float | -10…+10, step 0.1 | 0 |
| BODY | `body` | Float | -10…+10, step 0.1 | 0 |
| TAIL | `tail` | Float | -10…+10, step 0.1 | 0 |
| Saturation type | `satType` | Choice | SOFT / MEDIUM / HARD | SOFT (0) |
| DRIVE | `drive` | Float | 0…100 (%), step 1 | 0 |
| DRY/WET | `dryWet` | Float | 0…100 (%), step 1 | 100 |
| INPUT | `inputGain` | Float | -60…+12 dB | 0 |
| CLIP | `clip` | Float | -12…0 dB, step 0.1 | 0 |
| OUTPUT | `outputGain` | Float | -60…+12 dB | 0 |
| iPHONE | `iphone` | Float | 0…100 (%), step 1 | 0 |
| WINDOW | `waveformWindow` | Choice | 0.5s / 1s / 2s / 5s | 1s (1) |
| ZOOM | `waveZoom` | Choice | 0.25x / 0.5x / 1x / 2x / 5x / 10x | 2x (3) |
| FREEZE | `freeze` | Bool | — | false |

There is **no display-mode parameter** in v1: the waveform is a
single mono sum `(L+R)/2` of the processed output, drawn as one
colourful gradient waveform (green → cyan → violet), per-pixel
min/max envelope, scrolling (newest at the right). This matches
the user's brief — the display shows the processed output so the
adjustment changes are visible; L/R split modes can come later
if the user asks.
| Bypass | `bypass` | Bool | — | false |

Choice parameters are written and read as the **raw index**
(APVTS stores the denormalised index). Never divide by
numItems-1 — that was the CCK-Waveform v6 WINDOW/ZOOM bug.

## DSP mapping (the v1 focus: DRIVE)

- **Transient split**: detector = 100 Hz high-passed signal;
  fast envelope ~1 ms, slow envelope ~100 ms.
  `attackGain = clamp(1 + a*(ratio-1), 0.05, 3)` for ratio > 1
  (onsets), `tailGain = clamp(1 + t*(1-ratio), 0.05, 3)` for
  ratio < 1 (tails), where a, t are the knob values / 10.
  **BODY (v1.1)**: not an EQ any more — the hit is split into
  head / body / tail by an onset-triggered segment clock
  (rising edge of ratio > 2.0, 200 ms refractory), and BODY
  scales the body window (~15–120 ms after the hit) directly:
  `+10 dB` up (3.2×) / `-20 dB` down (0.1×). A little 250 Hz
  presence EQ (±3 dB) stays. Measured on a synthetic kick
  (55 Hz sine, exp decay + click): BODY +10 → body RMS +10.0 dB,
  BODY −10 → body RMS −16.7 dB (head untouched).
- **DRIVE (Drum Buss, v1.1 — dirtier)**: pre-gain into the
  shaper `pre = dbToGain(36 * drive^0.75 dB)` — 0% = ×1 (almost
  clean), 100% = +36 dB (×63, pushed hard), and the curve is
  steeper at the low end (25% already pushes ~+12.7 dB).
  Blend is steeper too: `blend = 1-(1-d)^2` (25% drive is
  already ~44% shaped). Curves (all asymmetric, +0.2·s², so
  the spectrum grows 2nd harmonics and the sound gets fat):
  SOFT `tanh(u)`, MEDIUM `u/(1+|u|)` (soft clip, 0.55 at u=1),
  HARD `clamp(u, ±1)` + 0.5 × 120 Hz low-pass of the clipped
  signal (bass boost). The shaped path has a ~15 Hz DC blocker
  (the asymmetry creates DC). Then loudness compensation:
  RMS followers (~30 ms) + makeup gain, smoothed asymmetric
  (down ~1 ms, up ~50 ms), clamped to ×0.25…×4.
  Measured (0.5-amplitude 1 kHz sine): drive 0 → output is the
  dry signal; drive 25% Soft → 2nd+3rd harmonic energy 0.0032
  (16× the v1.0 value of 0.0002); drive 100% → obvious
  distortion, peak < 1.0, RMS within ±6 dB of the input.
- **iPHONE psychoacoustic bass (new, 2027-01-01)**: iPhone
  speakers cannot reproduce below ~150 Hz, so a kick's 55 Hz
  fundamental is inaudible on a phone. The knob (green, bottom
  right between the SATURATION box and the meters, below OUTPUT)
  synthesises the 2nd (110 Hz) + 3rd (165 Hz) harmonics of the
  <120 Hz low band and adds them in the ~150–800 Hz band, where
  a phone speaker can reproduce them (missing-fundamental
  effect). The harmonics come from the low band's own amplitude
  (peak follower): `h2 = low² − peak²/2`, `h3 = 2·low³/peak² −
  1.5·low` — for a sine the fundamental cancels exactly, so the
  55 Hz fundamental is never boosted (a plain low EQ boost
  would be useless on a phone). 0% = off (bit-identical).
  Measured (55 Hz sine, 0.5 amplitude): iPHONE 100% leaves
  55 Hz at 0.99×, while 110 Hz rises 10× and 165 Hz 34×.
  Runs after DRY/WET, before the CLIP limiter.
- **CLIP limiter**: ceiling = CLIP dB; instant attack (gain jumps
  to the target when reduction is needed), ~80 ms release.
  GR = 20·log10(current gain), shown on the GR meter.

## JUCE 8 rules applied (learned from CCK-Waveform)

- Slider callbacks use `onValueChange` (no `onChange` on Slider).
- TextButton colours use `textColourOffId` / `textColourOnId`
  (no `textColourId`).
- `Graphics::drawLine` has no (Point, Point, float) overload —
  use `juce::Line<float>`.
- No `juce::Value::isValid()` (does not exist).
- Parameter writes via `getParameterAsValue(...).setValue(...)`;
  atomic reads via `p->load()`.
- `juce_generate_juce_header (CCK-Drum)` is present in CMakeLists.
- `project (CCK-Drum VERSION 1.0.0 LANGUAGES C CXX)` with
  `CMAKE_C_STANDARD 11` (JUCE needs C as well as C++).
