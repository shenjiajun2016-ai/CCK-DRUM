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

    // --- BODY peaking EQ (RBJ, ~250 Hz, Q = 1.0) ---
    // gainDb = knob * 0.6, so +/-10 reads as +/-6 dB.
    inline float bodyGainDb (float bodyKnob) noexcept
    {
        return std::clamp (bodyKnob, -10.0f, 10.0f) * 0.6f;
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
    struct TransientShaper
    {
        float hpLp = 0.0f;    // detector high-pass state
        float envFast = 0.0f, envSlow = 0.0f;
        Biquad bodyEq;
        float lastBodyDb = 0.0f;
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
            float y = x * attackGain (attack01, ratio) * tailGain (tail01, ratio);

            // BODY: 250 Hz peaking EQ, gain follows the knob.
            const float gdb = bodyGainDb (bodyKnob);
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
    // the shaper: 0 dB at 0%, +24 dB at 100%. The blend amount is the
    // drive itself, so at 0% the stage is exactly the dry signal
    // (pre-gain 1, blend 0) and at 100% it is fully shaped.
    inline float drivePreGainDb (float drive01) noexcept
    {
        return std::clamp (drive01, 0.0f, 1.0f) * 24.0f;
    }

    inline float drivePreGain (float drive01) noexcept
    {
        return dbToGain (drivePreGainDb (drive01));
    }

    enum class SatType { Soft = 0, Medium = 1, Hard = 2 };

    // SOFT — waveshaping (tanh): gentle, slope 1 at 0, saturates at +-1.
    inline float shapeSoft (float u) noexcept
    {
        return std::tanh (u);
    }

    // MEDIUM — limiting-style: u / (1 + |u|), slope 1 at 0, harder
    // than tanh in the mids, asymptotes at +-1.
    inline float shapeMedium (float u) noexcept
    {
        return u / (1.0f + std::abs (u));
    }

    // HARD — clipping: hard-clamps at +-1 (bass boost is added in
    // the stage, as a lowpassed blend — see DriveStage).
    inline float shapeHard (float u) noexcept
    {
        return std::clamp (u, -1.0f, 1.0f);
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
        bool initialised = false;          // first-sample RMS seeding

        void reset() noexcept
        {
            rmsIn = rmsOut = 0.0f;
            makeup = 1.0f;
            bassLp = 0.0f;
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

            // HARD bass boost: blend in a lowpassed copy of the
            // clipped signal (+~6 dB of low end, Drum Buss style).
            if (type == SatType::Hard)
            {
                bassLp = envelopeFollowerStep (bassLp, shaped, onePoleAlphaFc (120.0f, sampleRate));
                shaped = shaped + 0.5f * bassLp;
            }

            // Blend: 0% drive = pure dry, 100% = fully shaped.
            const float blended = u * (1.0f - d) + shaped * d;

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
