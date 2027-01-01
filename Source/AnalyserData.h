#pragma once

#include <cmath>
#include <algorithm>
#include <array>
#include <string>
#include <cstdio>

// CCK-DRUM v1 (2027-01-01) — drum tone processor.
// Pure DSP + display math, JUCE-free so tests/test_dsp.cpp can
// include this file with plain g++ and verify every formula.
//
// Signal chain (per channel, stereo, zero latency):
//   INPUT gain -> transient shaper (ATTACK/BODY/TAIL) -> DRIVE stage
//   -> DRY/WET mix (drive path only) -> CLIP limiter -> OUTPUT gain.
//
// DRIVE follows Ableton Live's Drum Buss (the user asked for that
// exact feel, 2027-01-01): Drive is 0-100% and pushes the input
// into the distortion stage — the harder the push, the heavier the
// distortion. The three types only change the shaping curve (Soft =
// waveshaping, Medium = limiting, Hard = clipping with bass boost).
// Drive controls the PRE-gain into the shaper; after shaping, a
// slow RMS auto-makeup holds the loudness steady so pushing the
// drive does not make the sound louder or quieter.

namespace DrumConstants
{
    inline float gainToDb (float gain) noexcept
    {
        return 20.0f * std::log10 (gain + 1e-12f);
    }

    inline float dbToGain (float db) noexcept
    {
        return std::pow (10.0f, db / 20.0f);
    }

    // One-pole coefficient for a time constant tau (seconds).
    inline float onePoleAlphaTau (float tauSeconds, float sampleRate) noexcept
    {
        if (tauSeconds <= 0.0f || sampleRate <= 0.0f)
            return 1.0f;
        return 1.0f - std::exp (-1.0f / (tauSeconds * sampleRate));
    }

    // One-pole coefficient for a -3 dB cutoff frequency.
    inline float onePoleAlphaFc (float freqHz, float sampleRate) noexcept
    {
        if (freqHz <= 0.0f || sampleRate <= 0.0f)
            return 1.0f;
        return 1.0f - std::exp (-6.2831855f * freqHz / sampleRate);
    }

    inline float envelopeFollowerStep (float prev, float input, float alpha) noexcept
    {
        return prev + alpha * (input - prev);
    }

    // --- Transient shaper gains (pure, per-sample) ---
    // ratio = envFast / envSlow: > 1 during an onset, ~1 steady,
    // -> 0 in the decay tail. attack01 / tail01 are knob/10 in
    // [-1, +1].
    // ATTACK scales the onset: +1 doubles a 2x onset, -1 removes it.
    inline float attackGain (float attack01, float ratio) noexcept
    {
        const float r = std::clamp (ratio, 0.0f, 4.0f);
        return std::clamp (1.0f + attack01 * (r - 1.0f), 0.05f, 3.0f);
    }

    // TAIL scales the decay only (ratio < 1): +1 doubles a fully
    // decayed tail, -1 kills it. Onsets (ratio >= 1) are untouched —
    // cranking TAIL must never eat the attack.
    inline float tailGain (float tail01, float ratio) noexcept
    {
        if (ratio >= 1.0f)
            return 1.0f;
        return std::clamp (1.0f + tail01 * (1.0f - ratio), 0.05f, 3.0f);
    }

    // --- BODY: the middle segment of the drum ---
    // The three big knobs are head / body / tail processing. BODY
    // must lift the kick's body up or shrink it down, not a subtle
    // +/-6 dB EQ: it scales the BODY SEGMENT (after the onset
    // transient, before the decay tail) directly. The segment is
    // timed from the onset (see TransientShaper): the body window
    // is ~15-120 ms after the hit. Mapping is asymmetric on
    // purpose — +10 dB up (3.2x, the body clearly lifts and gets
    // fat), -20 dB down (0.1x, the body clearly thins out).
    inline float bodyGainDb (float bodyKnob) noexcept
    {
        const float k = std::clamp (bodyKnob, -10.0f, 10.0f);
        return k >= 0.0f ? k * 1.0f : k * 2.0f; // +10 dB / -20 dB
    }

    inline float bodySegmentGain (float bodyKnob) noexcept
    {
        return dbToGain (bodyGainDb (bodyKnob));
    }

    // Body-segment weight vs time since the onset (seconds):
    // 0 before 8 ms (the head), ramps up 8-15 ms, 1 through
    // 120 ms, ramps down 120-180 ms, 0 after (the tail).
    // Linear ramps are click-free at these lengths.
    inline float bodySegmentWeight (float tSeconds) noexcept
    {
        if (tSeconds < 0.008f) return 0.0f;
        if (tSeconds < 0.015f) return (tSeconds - 0.008f) / 0.007f;
        if (tSeconds < 0.120f) return 1.0f;
        if (tSeconds < 0.180f) return 1.0f - (tSeconds - 0.120f) / 0.060f;
        return 0.0f;
    }

    struct BiquadCoeffs { float b0, b1, b2, a1, a2; };

    inline BiquadCoeffs peakingCoeffs (float freqHz, float q, float gainDb,
                                       float sampleRate) noexcept
    {
        const float A = std::pow (10.0f, gainDb / 40.0f);
        const float w0 = 6.2831855f * freqHz / sampleRate;
        const float alpha = std::sin (w0) / (2.0f * q);
        const float cosW = std::cos (w0);
        const float a0 = 1.0f + alpha / A;
        BiquadCoeffs c;
        c.b0 = (1.0f + alpha * A) / a0;
        c.b1 = (-2.0f * cosW) / a0;
        c.b2 = (1.0f - alpha * A) / a0;
        c.a1 = (-2.0f * cosW) / a0;
        c.a2 = (1.0f - alpha / A) / a0;
        return c;
    }

    struct Biquad
    {
        BiquadCoeffs coeffs { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
        float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;

        void setPeaking (float freqHz, float q, float gainDb, float sampleRate) noexcept
        {
            coeffs = peakingCoeffs (freqHz, q, gainDb, sampleRate);
        }

        void setHighpass (float freqHz, float q, float sampleRate) noexcept
        {
            const float w0 = 6.2831855f * freqHz / sampleRate;
            const float alpha = std::sin (w0) / (2.0f * q);
            const float cosW = std::cos (w0);
            const float a0 = 1.0f + alpha;
            coeffs.b0 = ((1.0f + cosW) * 0.5f) / a0;
            coeffs.b1 = (-(1.0f + cosW)) / a0;
            coeffs.b2 = ((1.0f + cosW) * 0.5f) / a0;
            coeffs.a1 = (-2.0f * cosW) / a0;
            coeffs.a2 = (1.0f - alpha) / a0;
        }

        float process (float x) noexcept
        {
            const float y = coeffs.b0 * x + coeffs.b1 * x1 + coeffs.b2 * x2
                          - coeffs.a1 * y1 - coeffs.a2 * y2;
            x2 = x1; x1 = x;
            y2 = y1; y1 = y;
            return y;
        }

        void reset() noexcept { x1 = x2 = y1 = y2 = 0.0f; }
    };

    // --- Transient shaper (one per channel) ---
    // Detector: one-pole high-pass at 100 Hz (like Drum Buss
    // Transients, which acts above 100 Hz), then a fast envelope
    // (~1 ms) and a slow envelope (~100 ms). The audio itself is
    // never filtered by the detector — only the gain is modulated.
    // The three knobs split the hit into head / body / tail:
    // ATTACK and TAIL are ratio-based (onset vs decay, as before);
    // BODY is timed from the ONSET — a rising edge of
    // ratio > 2.0 (re-armed only after a 200 ms refractory, so a
    // decaying kick cannot retrigger its own body window) starts
    // a segment clock, and BODY scales the body window (~15-120 ms
    // after the hit). Very fast repeated hits (< 200 ms apart)
    // share the first hit's body window; ATTACK/TAIL still work
    // per hit because they are ratio-based, not timed.
    struct TransientShaper
    {
        float hpLp = 0.0f;    // detector high-pass state
        float envFast = 0.0f, envSlow = 0.0f;
        Biquad bodyEq;
        float lastBodyDb = 0.0f;
        float timeSinceOnset = 1e9f; // segment clock (seconds)
        bool ratioWasAbove = false;  // onset rising-edge state
        bool prepared = false;

        void prepare (double sampleRate) noexcept
        {
            bodyEq.setPeaking (250.0f, 1.0f, 0.0f, (float) sampleRate);
            lastBodyDb = 0.0f;
            prepared = true;
        }

        void reset() noexcept
        {
            hpLp = envFast = envSlow = 0.0f;
            bodyEq.reset();
            lastBodyDb = 0.0f;
            timeSinceOnset = 1e9f;
            ratioWasAbove = false;
        }

        // attack01 / tail01 in [-1, +1] (knob / 10), bodyKnob -10..+10.
        float process (float x, float attack01, float bodyKnob, float tail01,
                       float sampleRate) noexcept
        {
            // Detector high-pass at 100 Hz.
            const float aHp = onePoleAlphaFc (100.0f, sampleRate);
            hpLp = envelopeFollowerStep (hpLp, x, aHp);
            const float det = std::abs (x - hpLp);

            envFast = envelopeFollowerStep (envFast, det, onePoleAlphaTau (0.001f, sampleRate));
            envSlow = envelopeFollowerStep (envSlow, det, onePoleAlphaTau (0.100f, sampleRate));

            const float ratio = envFast / (envSlow + 1e-6f);

            // Onset detection: rising edge of ratio > 2.0, re-armed
            // only 200 ms after the previous onset, so the decay's
            // own envelope ripple cannot restart the body window.
            const bool above = (ratio > 2.0f && envFast > 0.01f);
            if (above && ! ratioWasAbove && timeSinceOnset > 0.200f)
                timeSinceOnset = 0.0f;
            ratioWasAbove = above;
            timeSinceOnset += 1.0f / sampleRate;

            float y = x * attackGain (attack01, ratio) * tailGain (tail01, ratio);

            // BODY: scale the body segment directly (the head, the
            // first ~8 ms, is untouched; the tail fades out after
            // ~120 ms). Weight 0 -> gain 1 (no change), weight 1 ->
            // the full segment gain.
            const float w = bodySegmentWeight (timeSinceOnset);
            if (w > 0.0f)
                y *= 1.0f + w * (bodySegmentGain (bodyKnob) - 1.0f);

            // BODY presence: a little 250 Hz peaking EQ stays
            // (±3 dB) for low-mid presence, but the segment gain
            // above does the heavy lifting now.
            const float gdb = std::clamp (bodyKnob, -10.0f, 10.0f) * 0.3f;
            if (gdb != lastBodyDb)
            {
                bodyEq.setPeaking (250.0f, 1.0f, gdb, sampleRate);
                lastBodyDb = gdb;
            }
            return bodyEq.process (y);
        }
    };

    // --- DRIVE (Ableton Drum Buss style) ---
    // drive01 in [0, 1] (0-100%). Pre-gain pushes the signal into
    // the shaper: 0 dB at 0%, +36 dB at 100%. The curve is steeper
    // at the low end (25% already pushes ~+12.7 dB, where the old
    // linear 24 dB range gave only +6 dB) — even light drive must
    // add heavy colouration. The blend amount is steeper too (see
    // driveBlend), so at 0% the stage is exactly the dry signal
    // (pre-gain 1, blend 0) and at 100% it is fully shaped.
    inline float drivePreGainDb (float drive01) noexcept
    {
        const float d = std::clamp (drive01, 0.0f, 1.0f);
        return 36.0f * std::pow (d, 0.75f);
    }

    inline float drivePreGain (float drive01) noexcept
    {
        return dbToGain (drivePreGainDb (drive01));
    }

    // Blend into the shaped signal: steeper than linear at the low
    // end, so 25% drive is already ~44% shaped (was 25%).
    inline float driveBlend (float drive01) noexcept
    {
        const float d = std::clamp (drive01, 0.0f, 1.0f);
        return 1.0f - (1.0f - d) * (1.0f - d);
    }

    enum class SatType { Soft = 0, Medium = 1, Hard = 2 };

    // All three curves carry a small even-harmonic term
    // (+0.2 * s^2): the transfer is asymmetric, so the spectrum
    // grows 2nd-harmonic content and the sound gets fat, not just
    // clipped. The DC the asymmetry creates is removed by the
    // DC blocker in DriveStage (shaped path only, so drive 0%
    // stays bit-identical to dry).
    // SOFT — waveshaping (tanh): gentle, slope 1 at 0, saturates at +-1.
    inline float shapeSoft (float u) noexcept
    {
        const float s = std::tanh (u);
        return s + 0.2f * s * s;
    }

    // MEDIUM — limiting-style: u / (1 + |u|), slope 1 at 0, harder
    // than tanh in the mids, asymptotes at +-1.
    inline float shapeMedium (float u) noexcept
    {
        const float s = u / (1.0f + std::abs (u));
        return s + 0.2f * s * s;
    }

    // HARD — clipping: hard-clamps at +-1 (bass boost is added in
    // the stage, as a lowpassed blend — see DriveStage).
    inline float shapeHard (float u) noexcept
    {
        const float s = std::clamp (u, -1.0f, 1.0f);
        return s + 0.2f * s * s;
    }

    inline float shapeByType (SatType type, float u) noexcept
    {
        switch (type)
        {
            case SatType::Medium: return shapeMedium (u);
            case SatType::Hard:   return shapeHard (u);
            case SatType::Soft:
            default:              return shapeSoft (u);
        }
    }

    // Loudness compensation target: match the shaped RMS back to the
    // input RMS. Capped so a weird input can never blow the output
    // up (max +12 dB) or mute it (min -12 dB).
    inline float driveMakeupTarget (float rmsIn, float rmsOut) noexcept
    {
        if (rmsOut < 1e-9f)
            return 1.0f;
        return std::clamp (rmsIn / rmsOut, 0.25f, 4.0f);
    }

    struct DriveStage
    {
        float rmsIn = 0.0f, rmsOut = 0.0f; // ~100 ms followers
        float makeup = 1.0f;               // smoothed compensation gain
        float bassLp = 0.0f;               // HARD bass-boost lowpass state
        float dcLp = 0.0f;                 // DC-blocker lowpass state (shaped path)
        bool initialised = false;          // first-sample RMS seeding

        void reset() noexcept
        {
            rmsIn = rmsOut = 0.0f;
            makeup = 1.0f;
            bassLp = 0.0f;
            dcLp = 0.0f;
            initialised = false;
        }

        // Returns the WET (saturated) signal, loudness-compensated.
        // drive01 in [0, 1]; type picks the shaping curve.
        float process (float x, float drive01, SatType type, float sampleRate) noexcept
        {
            const float d = std::clamp (drive01, 0.0f, 1.0f);
            const float pre = drivePreGain (d);
            const float u = x * pre;

            float shaped = shapeByType (type, u);

            // DC blocker on the shaped path only: the asymmetric
            // curves create a DC offset (the even-harmonic term is
            // always positive); a one-pole high-pass at ~15 Hz
            // removes it without touching the harmonics. Drive 0%
            // never reaches this path (blend 0), so it stays dry.
            {
                const float aDc = onePoleAlphaFc (15.0f, sampleRate);
                dcLp = envelopeFollowerStep (dcLp, shaped, aDc);
                shaped -= dcLp;
            }

            // HARD bass boost: blend in a lowpassed copy of the
            // clipped signal (+~6 dB of low end, Drum Buss style).
            if (type == SatType::Hard)
            {
                bassLp = envelopeFollowerStep (bassLp, shaped, onePoleAlphaFc (120.0f, sampleRate));
                shaped = shaped + 0.5f * bassLp;
            }

            // Blend: 0% drive = pure dry, 100% = fully shaped.
            // The blend curve is steeper than linear (driveBlend),
            // so light drive already sounds saturated.
            const float blend = driveBlend (d);
            const float blended = u * (1.0f - blend) + shaped * blend;

            // RMS followers (~30 ms) on the way in and out, then a
            // smoothed makeup gain to hold loudness. 30 ms (not
            // 100 ms) so the target converges fast enough that a
            // sudden drive increase cannot overshoot for long; the
            // 200 Hz ripple of a squared sine is still ~-30 dB down
            // at that time constant, so the makeup stays steady.
            // The smoothing is ASYMMETRIC: turning DOWN is very
            // fast (~1 ms) so a loud start can never overshoot
            // while the followers settle; turning UP is slow
            // (~50 ms) so the gain does not pump. A fast downward
            // move is safe because the target itself is slow (the
            // 30 ms RMS followers), so the gain never chases the
            // waveform.
            // First sample: seed the followers with the actual
            // signal energy, so the makeup starts near the right
            // value instead of at 1.0.
            const float aRms = onePoleAlphaTau (0.030f, sampleRate);
            if (! initialised)
            {
                rmsIn = x * x;
                rmsOut = blended * blended;
                makeup = driveMakeupTarget (std::sqrt (rmsIn), std::sqrt (rmsOut));
                initialised = true;
            }
            else
            {
                rmsIn  = envelopeFollowerStep (rmsIn,  x * x,       aRms);
                rmsOut = envelopeFollowerStep (rmsOut, blended * blended, aRms);
                const float target = driveMakeupTarget (std::sqrt (rmsIn), std::sqrt (rmsOut));
                const float aMake = (target < makeup) ? onePoleAlphaTau (0.001f, sampleRate)
                                                      : onePoleAlphaTau (0.050f, sampleRate);
                makeup = envelopeFollowerStep (makeup, target, aMake);
            }

            return blended * makeup;
        }
    };

    // --- DRY/WET mix (drive path only) ---
    inline float dryWetMix (float dry, float wet, float wet01) noexcept
    {
        const float w = std::clamp (wet01, 0.0f, 1.0f);
        return dry * (1.0f - w) + wet * w;
    }

    // --- CLIP limiter (ceiling in dB, default 0, down to -12) ---
    // Gain computer: target gain is 1 below the ceiling, ceiling/|x|
    // above it (hard ceiling on the target; the smoothing below
    // makes the gain move fast-attack / slow-release instead of
    // jumping sample to sample).
    inline float limiterTargetGain (float x, float ceilingDb) noexcept
    {
        const float ceil = dbToGain (ceilingDb);
        const float a = std::abs (x);
        if (a <= ceil || a < 1e-9f)
            return 1.0f;
        return ceil / a;
    }

    struct ClipLimiter
    {
        float grGain = 1.0f; // smoothed gain, 1 = no reduction

        void reset() noexcept { grGain = 1.0f; }

        float process (float x, float ceilingDb, float sampleRate) noexcept
        {
            const float target = limiterTargetGain (x, ceilingDb);
            // Instant attack (the gain jumps straight to the target
            // when reduction is needed) so a peak can never slip
            // past the ceiling while the gain is still falling;
            // slow release (~80 ms) so the gain does not pump.
            const float alpha = (target < grGain) ? 1.0f
                                                  : onePoleAlphaTau (0.080f, sampleRate);
            grGain = envelopeFollowerStep (grGain, target, alpha);
            return x * grGain;
        }

        float getGrDb() const noexcept { return gainToDb (grGain); }
    };

    // --- iPHONE psychoacoustic bass (user request, 2027-01-01) ---
    // iPhone speakers cannot reproduce below ~150 Hz, so a kick's
    // 55 Hz fundamental is inaudible on a phone. This stage
    // synthesises the 2nd + 3rd harmonics of the <120 Hz low band
    // and adds them in the ~150-800 Hz band, where a phone speaker
    // CAN reproduce them — the ear then hears the kick's pitch
    // (missing-fundamental effect). The harmonics are generated
    // from the low band's own amplitude (peak follower), so the
    // fundamental cancels exactly for a sine at any level and the
    // 55 Hz fundamental is never boosted — a plain low EQ boost
    // would be useless on a phone.
    // 2nd harmonic: low^2 minus its mean (DC-free by construction:
    // for a sine, low^2 - A^2/2 = -A^2 cos2t / 2).
    // 3rd harmonic: 2*low^3/p2 - 1.5*low, where p2 is the squared
    // peak amplitude — for a sine this is pure 3rd at any level
    // (the fundamental cancels exactly:
    // 2*A^3(3sin-sin3)/4/A^2 - 1.5A sin = -A sin3/2).
    inline float iphoneHarmonic2 (float low, float peak) noexcept
    {
        // No guard constant here: at silence (low = peak = 0) this
        // must be exactly 0, and 0.5*peak^2 needs no protection
        // (there is no division).
        return low * low - 0.5f * peak * peak;
    }

    inline float iphoneHarmonic3 (float low, float peak) noexcept
    {
        const float p2 = peak * peak + 1e-6f;
        return 2.0f * low * low * low / p2 - 1.5f * low;
    }

    struct IphoneStage
    {
        float lp120 = 0.0f;   // low-band lowpass state (< 120 Hz)
        float peak = 0.0f;    // peak follower of the low band (50 ms release)
        Biquad hp;            // 2nd-order high-pass ~150 Hz (bandpass low end)
        float lp800 = 0.0f;   // 1-pole low-pass state (bandpass high end)
        bool prepared = false;

        void prepare (double sampleRate) noexcept
        {
            hp.setHighpass (150.0f, 0.707f, (float) sampleRate);
            prepared = true;
        }

        void reset() noexcept
        {
            lp120 = peak = lp800 = 0.0f;
            hp.reset();
        }

        // iphone01 in [0, 1] (0-100%). At 0 the output is exactly
        // the input (the stage is inaudible); at 1 the harmonics
        // are mixed in at full level.
        float process (float x, float iphone01, float sampleRate) noexcept
        {
            // Low band (< 120 Hz).
            const float aLp = onePoleAlphaFc (120.0f, sampleRate);
            lp120 = envelopeFollowerStep (lp120, x, aLp);
            const float low = lp120;

            // Peak follower of the low band (instant attack, ~50 ms
            // release so it tracks a decaying kick). Instant attack
            // also keeps the 3rd-harmonic division stable at the
            // onset: peak is never far below the current level.
            const float decay = std::exp (-1.0f / (0.050f * sampleRate));
            peak = std::max (std::abs (low), peak * decay);

            float h = 0.9f * iphoneHarmonic2 (low, peak)
                    + 0.6f * iphoneHarmonic3 (low, peak);

            // Bandpass ~150-800 Hz: keeps 110/165 Hz, drops any
            // residual fundamental and the top end.
            h = hp.process (h);
            const float a800 = onePoleAlphaFc (800.0f, sampleRate);
            lp800 = envelopeFollowerStep (lp800, h, a800);
            h = lp800;

            return x + std::clamp (iphone01, 0.0f, 1.0f) * 2.0f * h;
        }
    };

    // --- Knob value formatting (bipolar plain numbers, no units) ---
    // "+2.4", "-3.0", "+0.0" — one decimal, always a sign.
    inline std::string formatKnobValue (float v) noexcept
    {
        char buf[32];
        std::snprintf (buf, sizeof (buf), "%+.1f", (double) v);
        return std::string (buf);
    }

    // --- Waveform display (same conventions as CCK-Waveform) ---
    inline float waveformZoomGain (int zoomIndex) noexcept
    {
        static constexpr float gains[6] = { 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f };
        return gains[static_cast<size_t> (std::clamp (zoomIndex, 0, 5))];
    }

    inline float waveformWindowSeconds (int windowIndex) noexcept
    {
        static constexpr float windows[4] = { 0.5f, 1.0f, 2.0f, 5.0f };
        return windows[static_cast<size_t> (std::clamp (windowIndex, 0, 3))];
    }

    inline bool isMajorDbGridline (float db) noexcept
    {
        return db == 0.0f || db == -6.0f || db == -12.0f
            || db == -24.0f || db == -48.0f;
    }

    inline float waveformSampleToOffset (float sample, float zoomGain,
                                         float halfHeight) noexcept
    {
        return sample * zoomGain * halfHeight;
    }

    inline float waveformDbToOffset (float db, float zoomGain,
                                     float halfHeight) noexcept
    {
        return dbToGain (db) * zoomGain * halfHeight;
    }

    // APVTS Choice convention (the CCK-Waveform v5 WINDOW/ZOOM bug):
    // the ValueTree holds DENORMALISED values — a Choice parameter's
    // property IS its index. Write the index; read it back with
    // rounding + clamping. Never idx/(n-1).
    inline int choiceIndexFromDenormalised (float denormalised, int numItems) noexcept
    {
        return std::clamp (static_cast<int> (std::lround (denormalised)), 0, numItems - 1);
    }

    inline float choiceDenormalisedFromIndex (int index) noexcept
    {
        return static_cast<float> (index);
    }

    // --- Level display ---
    // Display level in dBFS, floored at -60 dBFS (silence reads
    // -60.0 dB, never -240).
    inline float displayLevelDb (float gain) noexcept
    {
        return std::max (-60.0f, gainToDb (gain));
    }

    // Level-meter colour code: 0 = white (below -6 dB),
    // 1 = yellow (-6 dB to 0 dB), 2 = red (clip, >= 0 dBFS).
    inline int levelMeterColourCode (float db) noexcept
    {
        if (db >= 0.0f)
            return 2;
        if (db >= -6.0f)
            return 1;
        return 0;
    }

    // --- Animated aurora starfield (same idea as CCK-Waveform v6) ---
    inline float starTwinkleAlpha (float baseAlpha, float phase,
                                   float timeSeconds, float rateHz) noexcept
    {
        const float s = std::sin (phase + 6.2831855f * rateHz * timeSeconds);
        return std::clamp (baseAlpha * (0.55f + 0.45f * s), 0.0f, 1.0f);
    }

    inline float starDriftOffset (float timeSeconds, float pxPerSecond,
                                  float width) noexcept
    {
        if (width <= 0.0f)
            return 0.0f;
        const float d = std::fmod (timeSeconds * pxPerSecond, width);
        return d < 0.0f ? d + width : d;
    }

    // Aurora waveform gradient, left -> right: green -> cyan -> violet.
    // t in [0, 1] across the display width. Returns 0..1 RGB.
    struct AuroraRgb { float r, g, b; };
    inline AuroraRgb auroraWaveColour (float t) noexcept
    {
        const float x = std::clamp (t, 0.0f, 1.0f);
        const AuroraRgb green { 0.35f, 1.0f, 0.45f };
        const AuroraRgb cyan  { 0.20f, 0.90f, 1.0f };
        const AuroraRgb violet { 0.75f, 0.40f, 1.0f };
        if (x < 0.5f)
        {
            const float f = x * 2.0f;
            return { green.r + (cyan.r - green.r) * f,
                     green.g + (cyan.g - green.g) * f,
                     green.b + (cyan.b - green.b) * f };
        }
        const float f = (x - 0.5f) * 2.0f;
        return { cyan.r + (violet.r - cyan.r) * f,
                 cyan.g + (violet.g - cyan.g) * f,
                 cyan.b + (violet.b - cyan.b) * f };
    }
}
