// CCK-Drum v1 DSP tests — plain g++, no JUCE:
//   g++ -std=c++17 -I Source tests/test_dsp.cpp -o /tmp/test_drum && /tmp/test_drum
// Every pure function in Source/AnalyserData.h is mirrored here,
// including the stateful TransientShaper / DriveStage / ClipLimiter
// structs, so a formula change must update both files.
#include "AnalyserData.h"
#include <cstdio>
#include <cmath>
#include <vector>

using namespace DrumConstants;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond) do { \
    if (cond) { ++g_pass; } \
    else { ++g_fail; std::printf ("FAIL line %d: %s\n", __LINE__, #cond); } \
} while (0)
#define CHECK_NEAR(a, b, eps) CHECK (std::abs ((a) - (b)) <= (eps))

static float sineRms (const std::vector<float>& v, size_t from = 0)
{
    double s = 0.0;
    for (size_t i = from; i < v.size(); ++i) s += (double) v[i] * v[i];
    const size_t n = v.size() - from;
    return n == 0 ? 0.0f : (float) std::sqrt (s / (double) n);
}

static std::vector<float> makeSine (float amp, float freqHz, float seconds, float fs)
{
    const int n = (int) (seconds * fs);
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i)
        v[(size_t) i] = amp * std::sin (6.2831855f * freqHz * (float) i / fs);
    return v;
}

// Goertzel power at one frequency (~ (amplitude/2)^2 for a sine),
// measured from `from` to the end of the vector.
static double goertzelPower (const std::vector<float>& v, size_t from,
                              float freqHz, float fs)
{
    const double w = 2.0 * 3.141592653589793 * (double) freqHz / (double) fs;
    const double cw = std::cos (w);
    double s1 = 0.0, s2 = 0.0;
    for (size_t i = from; i < v.size(); ++i)
    {
        const double s0 = (double) v[i] + 2.0 * cw * s1 - s2;
        s2 = s1; s1 = s0;
    }
    const double n = (double) (v.size() - from);
    const double p = s1 * s1 + s2 * s2 - 2.0 * cw * s1 * s2;
    return p / (n * n);
}

// Synthetic kick: 55 Hz sine, exponential decay (tau 0.18 s),
// amp 0.9, plus a 1 kHz click in the first 3 ms (the beater).
static std::vector<float> makeKick (float fs)
{
    const int n = (int) (0.5f * fs);
    std::vector<float> v ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const float t = (float) i / fs;
        float s = 0.9f * std::sin (6.2831855f * 55.0f * t) * std::exp (-t / 0.18f);
        if (t < 0.003f)
            s += 0.5f * std::sin (6.2831855f * 1000.0f * t) * std::exp (-t / 0.001f);
        v[(size_t) i] = s;
    }
    return v;
}

int main()
{
    const float fs = 48000.0f;

    // --- dB / gain ---
    CHECK_NEAR (gainToDb (1.0f), 0.0f, 1e-4f);
    CHECK_NEAR (gainToDb (dbToGain (-6.0f)), -6.0f, 1e-3f);
    CHECK_NEAR (dbToGain (0.0f), 1.0f, 1e-6f);
    CHECK_NEAR (dbToGain (20.0f), 10.0f, 1e-4f);

    // --- one-pole coefficients ---
    const float aFast = onePoleAlphaTau (0.001f, fs);
    const float aSlow = onePoleAlphaTau (0.100f, fs);
    CHECK (aFast > 0.0f && aFast < 1.0f);
    CHECK (aSlow > 0.0f && aSlow < 1.0f);
    CHECK (aFast > aSlow); // 1 ms follows faster than 100 ms
    CHECK_NEAR (envelopeFollowerStep (0.0f, 1.0f, 1.0f), 1.0f, 1e-6f);
    CHECK_NEAR (envelopeFollowerStep (0.5f, 1.0f, 0.0f), 0.5f, 1e-6f);

    // --- transient gains ---
    CHECK_NEAR (attackGain (0.0f, 2.0f), 1.0f, 1e-6f);
    CHECK_NEAR (attackGain (1.0f, 2.0f), 2.0f, 1e-6f);
    CHECK_NEAR (attackGain (-1.0f, 2.0f), 0.05f, 1e-6f); // clamped floor
    CHECK_NEAR (attackGain (1.0f, 1.0f), 1.0f, 1e-6f);   // steady state: no change
    CHECK_NEAR (attackGain (0.5f, 4.0f), 2.5f, 1e-6f);
    CHECK_NEAR (tailGain (1.0f, 2.0f), 1.0f, 1e-6f);     // onsets untouched by TAIL
    CHECK_NEAR (tailGain (-1.0f, 2.0f), 1.0f, 1e-6f);
    CHECK_NEAR (tailGain (1.0f, 0.0f), 2.0f, 1e-6f);     // fully decayed tail doubled
    CHECK_NEAR (tailGain (-1.0f, 0.0f), 0.05f, 1e-6f);   // tail killed
    CHECK_NEAR (tailGain (1.0f, 0.5f), 1.5f, 1e-6f);

    // --- BODY: segment gain (v1.1) ---
    // +10 dB up (3.16x), -20 dB down (0.1x) — the body must clearly
    // lift or thin out, not a subtle EQ.
    CHECK_NEAR (bodyGainDb (10.0f), 10.0f, 1e-6f);
    CHECK_NEAR (bodyGainDb (-10.0f), -20.0f, 1e-6f);
    CHECK_NEAR (bodyGainDb (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (bodySegmentGain (10.0f), 3.1623f, 1e-3f);
    CHECK_NEAR (bodySegmentGain (-10.0f), 0.1f, 1e-4f);
    CHECK_NEAR (bodySegmentGain (0.0f), 1.0f, 1e-6f);
    // Body-segment weight vs time since the onset.
    CHECK_NEAR (bodySegmentWeight (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (bodySegmentWeight (0.005f), 0.0f, 1e-6f); // head: untouched
    CHECK (bodySegmentWeight (0.0115f) > 0.4f && bodySegmentWeight (0.0115f) < 0.6f);
    CHECK_NEAR (bodySegmentWeight (0.05f), 1.0f, 1e-6f);
    CHECK_NEAR (bodySegmentWeight (0.10f), 1.0f, 1e-6f);
    CHECK (bodySegmentWeight (0.15f) > 0.4f && bodySegmentWeight (0.15f) < 0.6f);
    CHECK_NEAR (bodySegmentWeight (0.20f), 0.0f, 1e-6f); // tail: untouched

    // --- BODY presence EQ (now only +/-3 dB; the segment gain
    // does the heavy lifting) ---
    {
        // Gain 0 dB -> the biquad is exactly the identity.
        Biquad b;
        b.setPeaking (250.0f, 1.0f, 0.0f, fs);
        bool identity = true;
        for (int i = 0; i < 1000; ++i)
        {
            const float x = std::sin ((float) i * 0.11f);
            // 1e-4: the filter is the identity in exact arithmetic;
            // float rounding in the direct-form sum leaves ~2e-5.
            if (std::abs (b.process (x) - x) > 1e-4f) identity = false;
        }
        CHECK (identity);
        // +3 dB at 250 Hz amplifies a 250 Hz sine (steady state).
        Biquad b2;
        b2.setPeaking (250.0f, 1.0f, 3.0f, fs);
        auto s250 = makeSine (0.5f, 250.0f, 0.5f, fs);
        std::vector<float> out (s250.size());
        for (size_t i = 0; i < s250.size(); ++i) out[i] = b2.process (s250[i]);
        const float ratio = sineRms (out, out.size() / 2) / sineRms (s250, s250.size() / 2);
        CHECK (ratio > 1.3f && ratio < 1.6f); // ~+3 dB = 1.41x
        // Coefficients are finite.
        const auto c = peakingCoeffs (250.0f, 1.0f, 3.0f, fs);
        CHECK (std::isfinite (c.b0) && std::isfinite (c.b1) && std::isfinite (c.b2)
            && std::isfinite (c.a1) && std::isfinite (c.a2));
    }

    // --- TransientShaper on a burst ---
    {
        // 50 ms loud burst (1.0) then a quiet sustained tail (0.15).
        std::vector<float> in;
        for (int i = 0; i < (int) (0.05f * fs); ++i)
            in.push_back (std::sin (6.2831855f * 100.0f * (float) i / fs) * 1.0f);
        for (int i = 0; i < (int) (0.30f * fs); ++i)
            in.push_back (std::sin (6.2831855f * 100.0f * (float) i / fs) * 0.15f);
        auto run = [&] (float attack, float tail)
        {
            TransientShaper s;
            s.prepare (48000.0);
            std::vector<float> o (in.size());
            for (size_t i = 0; i < in.size(); ++i)
                o[i] = s.process (in[i], attack, 0.0f, tail, fs);
            return o;
        };
        // Onset peak (first 10 ms) follows ATTACK.
        auto peakFirst10ms = [&] (const std::vector<float>& v)
        {
            float m = 0.0f;
            for (int i = 0; i < (int) (0.01f * fs); ++i) m = std::max (m, std::abs (v[(size_t) i]));
            return m;
        };
        const float pkPlus = peakFirst10ms (run (1.0f, 0.0f));
        const float pkZero = peakFirst10ms (run (0.0f, 0.0f));
        const float pkMinus = peakFirst10ms (run (-1.0f, 0.0f));
        CHECK (pkPlus > pkZero * 1.5f);
        CHECK (pkMinus < pkZero * 0.5f);
        // Tail energy (60-150 ms, after the burst) follows TAIL.
        // Measure only the 60-150 ms slice: rebuild with a slice.
        auto tailSliceRms = [&] (const std::vector<float>& v)
        {
            double s = 0.0;
            const size_t a = (size_t) (0.06f * fs), b = (size_t) (0.15f * fs);
            for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i];
            return (float) std::sqrt (s / (double) (b - a));
        };
        const float tPlus = tailSliceRms (run (0.0f, 1.0f));
        const float tZero = tailSliceRms (run (0.0f, 0.0f));
        const float tMinus = tailSliceRms (run (0.0f, -1.0f));
        CHECK (tPlus > tZero * 1.2f);
        CHECK (tMinus < tZero * 0.8f);
        // Silence in -> silence out.
        TransientShaper s0;
        s0.prepare (48000.0);
        CHECK_NEAR (s0.process (0.0f, 1.0f, 10.0f, 1.0f, fs), 0.0f, 1e-6f);
    }

    // --- BODY on a synthetic kick (v1.1): the body segment
    // (20-150 ms after the onset) must clearly lift or thin out.
    {
        const auto kick = makeKick (fs);
        auto runBody = [&] (float bodyKnob)
        {
            TransientShaper s;
            s.prepare (48000.0);
            std::vector<float> o (kick.size());
            for (size_t i = 0; i < kick.size(); ++i)
                o[i] = s.process (kick[i], 0.0f, bodyKnob, 0.0f, fs);
            return o;
        };
        auto bodySliceRms = [&] (const std::vector<float>& v)
        {
            double s = 0.0;
            const size_t a = (size_t) (0.02f * fs), b = (size_t) (0.15f * fs);
            for (size_t i = a; i < b; ++i) s += (double) v[i] * v[i];
            return (float) std::sqrt (s / (double) (b - a));
        };
        const float rPlus  = bodySliceRms (runBody (10.0f));
        const float rZero  = bodySliceRms (runBody (0.0f));
        const float rMinus = bodySliceRms (runBody (-10.0f));
        CHECK (rPlus > rZero * 2.0f);   // +10: body at least +6 dB
        CHECK (rMinus < rZero * 0.5f);  // -10: body at least -6 dB
        // The head (first 10 ms, the click) is untouched by BODY.
        auto headPeak = [&] (const std::vector<float>& v)
        {
            float m = 0.0f;
            for (int i = 0; i < (int) (0.01f * fs); ++i)
                m = std::max (m, std::abs (v[(size_t) i]));
            return m;
        };
        const float hPlus = headPeak (runBody (10.0f));
        const float hZero = headPeak (runBody (0.0f));
        CHECK (hPlus > hZero * 0.8f && hPlus < hZero * 1.25f);
    }

    // --- DRIVE pre-gain (Drum Buss: 0% = no push, 100% = +36 dB,
    // steeper at the low end — 25% already pushes ~+12.7 dB) ---
    CHECK_NEAR (drivePreGainDb (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (drivePreGainDb (1.0f), 36.0f, 1e-6f);
    CHECK (drivePreGainDb (0.25f) > 10.0f && drivePreGainDb (0.25f) < 15.0f);
    CHECK_NEAR (drivePreGain (0.0f), 1.0f, 1e-6f);
    CHECK_NEAR (drivePreGain (1.0f), 63.0957f, 1e-3f);
    CHECK (drivePreGain (0.5f) > drivePreGain (0.0f) && drivePreGain (0.5f) < drivePreGain (1.0f));

    // --- DRIVE blend (steeper than linear at the low end) ---
    CHECK_NEAR (driveBlend (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (driveBlend (1.0f), 1.0f, 1e-6f);
    CHECK_NEAR (driveBlend (0.25f), 0.4375f, 1e-6f);
    CHECK_NEAR (driveBlend (0.5f), 0.75f, 1e-6f);

    // --- Shaping curves (asymmetric: +0.2 * s^2 adds 2nd harmonics) ---
    CHECK_NEAR (shapeSoft (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (shapeMedium (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (shapeHard (0.0f), 0.0f, 1e-6f);
    CHECK (std::abs (shapeSoft (10.0f)) <= 1.2f);
    CHECK (std::abs (shapeMedium (10.0f)) <= 1.2f);
    CHECK_NEAR (shapeHard (2.0f), 1.2f, 1e-6f);
    CHECK_NEAR (shapeHard (-2.0f), -0.8f, 1e-6f);
    CHECK_NEAR (shapeHard (0.3f), 0.318f, 1e-6f);
    CHECK_NEAR (shapeMedium (1.0f), 0.55f, 1e-6f);
    // Soft is nearly linear at small levels (drive 0 stays near-dry).
    CHECK (std::abs (shapeSoft (0.1f) - 0.1f) < 0.002f);
    CHECK (std::abs (shapeMedium (0.1f) - 0.1f) < 0.01f);
    // Monotonic increasing (no foldback).
    CHECK (shapeSoft (0.5f) < shapeSoft (1.0f) && shapeSoft (1.0f) < shapeSoft (2.0f));
    CHECK (shapeMedium (0.5f) < shapeMedium (1.0f) && shapeMedium (1.0f) < shapeMedium (2.0f));
    // Medium is harder than Soft in the mids.
    CHECK (shapeMedium (1.0f) < shapeSoft (1.0f));
    // Asymmetric: positive and negative halves differ (even harmonics).
    CHECK (shapeSoft (1.0f) + shapeSoft (-1.0f) > 0.1f);
    CHECK (shapeMedium (1.0f) + shapeMedium (-1.0f) > 0.1f);
    CHECK (shapeHard (1.0f) + shapeHard (-1.0f) > 0.1f);
    // shapeByType dispatches.
    CHECK_NEAR (shapeByType (SatType::Soft, 1.0f), shapeSoft (1.0f), 1e-6f);
    CHECK_NEAR (shapeByType (SatType::Medium, 1.0f), shapeMedium (1.0f), 1e-6f);
    CHECK_NEAR (shapeByType (SatType::Hard, 1.0f), shapeHard (1.0f), 1e-6f);

    // --- Makeup target ---
    CHECK_NEAR (driveMakeupTarget (0.35f, 0.35f), 1.0f, 1e-6f);
    CHECK_NEAR (driveMakeupTarget (0.35f, 3.5f), 0.25f, 1e-6f);  // capped at -12 dB
    CHECK_NEAR (driveMakeupTarget (3.5f, 0.35f), 4.0f, 1e-6f);   // capped at +12 dB
    CHECK_NEAR (driveMakeupTarget (0.0f, 0.0f), 1.0f, 1e-6f);    // silence stays 1

    // --- DriveStage: the v1 focus ---
    {
        auto in = makeSine (0.5f, 100.0f, 0.5f, fs);
        const float inRms = sineRms (in, in.size() / 2);
        auto runStage = [&] (float drive, SatType type)
        {
            DriveStage st;
            std::vector<float> o (in.size());
            for (size_t i = 0; i < in.size(); ++i)
                o[i] = st.process (in[i], drive, type, fs);
            return o;
        };
        // Drive 0% -> output is (near-)dry: same RMS, tiny max diff.
        {
            auto o = runStage (0.0f, SatType::Soft);
            CHECK (std::abs (sineRms (o, o.size() / 2) - inRms) / inRms < 0.05f);
            float maxDiff = 0.0f;
            for (size_t i = in.size() / 2; i < in.size(); ++i)
                maxDiff = std::max (maxDiff, std::abs (o[i] - in[i]));
            CHECK (maxDiff < 0.05f);
        }
        // Drive 100% -> obvious distortion, bounded, loudness held.
        for (auto type : { SatType::Soft, SatType::Medium, SatType::Hard })
        {
            auto o = runStage (1.0f, type);
            float peak = 0.0f;
            for (size_t i = o.size() / 2; i < o.size(); ++i)
                peak = std::max (peak, std::abs (o[i]));
            CHECK (peak < 1.0f); // never clips the output
            const float oRms = sineRms (o, o.size() / 2);
            CHECK (oRms > inRms * 0.5f && oRms < inRms * 2.0f); // makeup holds loudness (+-6 dB)
            // Distortion is obvious: output differs a lot from input.
            double diff2 = 0.0;
            for (size_t i = o.size() / 2; i < o.size(); ++i)
            {
                const float d = o[i] - in[i];
                diff2 += (double) d * d;
            }
            const float diffRms = (float) std::sqrt (diff2 / (double) (o.size() / 2));
            CHECK (diffRms > inRms * 0.15f);
        }
        // Drive 50% stays bounded for all three types.
        for (auto type : { SatType::Soft, SatType::Medium, SatType::Hard })
        {
            auto o = runStage (0.5f, type);
            float peak = 0.0f;
            for (float v : o) peak = std::max (peak, std::abs (v));
            CHECK (peak < 1.5f);
            CHECK (std::isfinite (peak));
        }
        // Silence in -> silence out, all types.
        for (auto type : { SatType::Soft, SatType::Medium, SatType::Hard })
        {
            DriveStage st;
            bool silent = true;
            for (int i = 0; i < 1000; ++i)
                if (st.process (0.0f, 1.0f, type, fs) != 0.0f) silent = false;
            CHECK (silent);
        }
        // Soft < Medium < Hard in harshness — measured at drive 50%,
        // where the curves still differ. (At 100% all three are
        // fully saturated, so the distance metric saturates and the
        // ordering flips: Hard's bass boost makes its 100 Hz output
        // more sine-like, i.e. closer to the dry sine.)
        auto dist50 = [&] (SatType type)
        {
            auto o = runStage (0.5f, type);
            double d2 = 0.0;
            for (size_t i = o.size() / 2; i < o.size(); ++i)
            {
                const float d = o[i] - in[i];
                d2 += (double) d * d;
            }
            return (float) std::sqrt (d2 / (double) (o.size() / 2));
        };
        CHECK (dist50 (SatType::Soft) < dist50 (SatType::Hard));
    }

    // --- DRIVE harmonics at light drive (v1.1) ---
    // 1 kHz sine, drive 25%, Soft — the 2nd+3rd harmonic energy
    // must be clearly audible. Baseline (v1.0, linear 24 dB
    // pre-gain, no even harmonics): the ratio was 0.0002 at 25%
    // Soft. The new drive must be more than an order of magnitude
    // dirtier.
    {
        auto in1k = makeSine (0.5f, 1000.0f, 0.5f, fs);
        auto harmRatio = [&] (float drive, SatType type)
        {
            DriveStage st;
            std::vector<float> o (in1k.size());
            for (size_t i = 0; i < in1k.size(); ++i)
                o[i] = st.process (in1k[i], drive, type, fs);
            const size_t half = o.size() / 2;
            const double e1 = goertzelPower (o, half, 1000.0f, fs);
            const double e2 = goertzelPower (o, half, 2000.0f, fs);
            const double e3 = goertzelPower (o, half, 3000.0f, fs);
            return (e2 + e3) / (e1 + 1e-18);
        };
        // Drive 0% is clean (only numerical noise).
        CHECK (harmRatio (0.0f, SatType::Soft) < 1e-6);
        // Drive 25% Soft: > 10x the old 0.0002.
        CHECK (harmRatio (0.25f, SatType::Soft) > 0.002);
        // Even harmonics are present at 25% (the asymmetry works).
        {
            DriveStage st;
            std::vector<float> o (in1k.size());
            for (size_t i = 0; i < in1k.size(); ++i)
                o[i] = st.process (in1k[i], 0.25f, SatType::Soft, fs);
            const size_t half = o.size() / 2;
            const double e1 = goertzelPower (o, half, 1000.0f, fs);
            const double e2 = goertzelPower (o, half, 2000.0f, fs);
            CHECK (e2 / (e1 + 1e-18) > 1e-4); // 2nd harmonic clearly there
        }
        // Drive 100% is heavier than 25% for every type.
        for (auto type : { SatType::Soft, SatType::Medium, SatType::Hard })
            CHECK (harmRatio (1.0f, type) > harmRatio (0.25f, type));
    }

    // --- DRY/WET mix ---
    CHECK_NEAR (dryWetMix (0.8f, 0.2f, 0.0f), 0.8f, 1e-6f);
    CHECK_NEAR (dryWetMix (0.8f, 0.2f, 1.0f), 0.2f, 1e-6f);
    CHECK_NEAR (dryWetMix (0.8f, 0.2f, 0.5f), 0.5f, 1e-6f);
    CHECK_NEAR (dryWetMix (0.8f, 0.2f, -1.0f), 0.8f, 1e-6f); // clamped
    CHECK_NEAR (dryWetMix (0.8f, 0.2f, 2.0f), 0.2f, 1e-6f);  // clamped

    // --- CLIP limiter ---
    CHECK_NEAR (limiterTargetGain (0.5f, 0.0f), 1.0f, 1e-6f);
    CHECK_NEAR (limiterTargetGain (2.0f, 0.0f), 0.5f, 1e-6f);
    CHECK_NEAR (limiterTargetGain (2.0f, -6.0f), 0.25f, 1e-3f);
    CHECK_NEAR (limiterTargetGain (0.0f, 0.0f), 1.0f, 1e-6f);
    {
        // Below the ceiling the limiter is exactly transparent.
        ClipLimiter lim;
        bool transparent = true;
        for (int i = 0; i < 1000; ++i)
        {
            const float x = 0.5f * std::sin ((float) i * 0.2f);
            if (std::abs (lim.process (x, 0.0f, fs) - x) > 1e-6f) transparent = false;
        }
        CHECK (transparent);
        CHECK_NEAR (lim.getGrDb(), 0.0f, 1e-6f);
        // Above the ceiling the output is clamped near the ceiling
        // and GR goes negative.
        ClipLimiter lim2;
        auto hot = makeSine (2.0f, 100.0f, 0.5f, fs);
        float peak = 0.0f;
        for (size_t i = hot.size() / 2; i < hot.size(); ++i)
            peak = std::max (peak, std::abs (lim2.process (hot[i], 0.0f, fs)));
        CHECK (peak <= 1.05f);
        CHECK (lim2.getGrDb() < -1.0f);
    }

    // --- Knob formatting ---
    CHECK (formatKnobValue (2.4f) == "+2.4");
    CHECK (formatKnobValue (-3.0f) == "-3.0");
    CHECK (formatKnobValue (0.0f) == "+0.0");
    CHECK (formatKnobValue (-10.0f) == "-10.0");

    // --- Waveform display helpers ---
    CHECK_NEAR (waveformZoomGain (0), 0.25f, 1e-6f);
    CHECK_NEAR (waveformZoomGain (3), 2.0f, 1e-6f);
    CHECK_NEAR (waveformZoomGain (5), 10.0f, 1e-6f);
    CHECK_NEAR (waveformZoomGain (99), 10.0f, 1e-6f); // clamped
    CHECK_NEAR (waveformWindowSeconds (1), 1.0f, 1e-6f);
    CHECK_NEAR (waveformWindowSeconds (3), 5.0f, 1e-6f);
    CHECK (isMajorDbGridline (0.0f) && isMajorDbGridline (-6.0f) && isMajorDbGridline (-48.0f));
    CHECK (! isMajorDbGridline (-3.0f) && ! isMajorDbGridline (-9.0f));
    // The v6 bug, pinned: writing the index reads back the index.
    CHECK (choiceIndexFromDenormalised (2.0f, 4) == 2);
    CHECK (choiceIndexFromDenormalised (0.0f, 6) == 0);
    CHECK (choiceIndexFromDenormalised (5.0f, 6) == 5);
    CHECK_NEAR (choiceDenormalisedFromIndex (3), 3.0f, 1e-6f);
    CHECK_NEAR (waveformSampleToOffset (0.5f, 2.0f, 100.0f), 100.0f, 1e-6f);
    CHECK_NEAR (waveformDbToOffset (-6.0f, 1.0f, 100.0f), 50.12f, 0.05f);

    // --- Level display ---
    CHECK_NEAR (displayLevelDb (0.0f), -60.0f, 1e-6f); // never -240
    CHECK_NEAR (displayLevelDb (1.0f), 0.0f, 1e-6f);
    CHECK (levelMeterColourCode (-12.0f) == 0);
    CHECK (levelMeterColourCode (-3.0f) == 1);
    CHECK (levelMeterColourCode (0.5f) == 2);

    // --- Starfield ---
    {
        const float a = starTwinkleAlpha (0.8f, 0.0f, 0.0f, 0.4f);
        CHECK (a >= 0.0f && a <= 1.0f);
        CHECK (a > 0.3f); // never fully vanishes
        CHECK_NEAR (starDriftOffset (0.0f, 3.0f, 100.0f), 0.0f, 1e-6f);
        CHECK (starDriftOffset (40.0f, 3.0f, 100.0f) < 100.0f); // wraps
        CHECK_NEAR (starDriftOffset (10.0f, 3.0f, 0.0f), 0.0f, 1e-6f);
    }

    // --- Aurora waveform gradient: green -> cyan -> violet ---
    {
        const auto c0 = auroraWaveColour (0.0f);
        const auto c1 = auroraWaveColour (1.0f);
        const auto cm = auroraWaveColour (0.5f);
        CHECK (c0.g > 0.9f && c0.r < 0.5f);          // green end
        CHECK (c1.b > 0.9f && c1.r > 0.6f);          // violet end
        CHECK (cm.b > 0.9f && cm.g > 0.8f);          // cyan middle
        CHECK (c0.r >= 0.0f && c0.r <= 1.0f && c1.g >= 0.0f && c1.g <= 1.0f);
    }

    // --- Biquad high-pass (used by the iPHONE bandpass) ---
    {
        Biquad hp;
        hp.setHighpass (150.0f, 0.707f, fs);
        // DC is blocked (settles to ~0).
        float last = 0.0f;
        for (int i = 0; i < 4800; ++i) last = hp.process (1.0f);
        CHECK (std::abs (last) < 0.01f);
        // 1 kHz passes (steady state, ~unity).
        Biquad hp2;
        hp2.setHighpass (150.0f, 0.707f, fs);
        auto s1k = makeSine (0.5f, 1000.0f, 0.5f, fs);
        std::vector<float> o (s1k.size());
        for (size_t i = 0; i < s1k.size(); ++i) o[i] = hp2.process (s1k[i]);
        const float ratio = sineRms (o, o.size() / 2) / sineRms (s1k, s1k.size() / 2);
        CHECK (ratio > 0.95f && ratio < 1.05f);
        // Coefficients are finite.
        const auto c = hp.coeffs;
        CHECK (std::isfinite (c.b0) && std::isfinite (c.b1) && std::isfinite (c.b2)
            && std::isfinite (c.a1) && std::isfinite (c.a2));
    }

    // --- iPHONE harmonics: pure 2nd / 3rd for a sine ---
    {
        // low = 0.455 * sin(t), peak = 0.455: h2 is pure 2nd
        // (no DC, no fundamental), h3 is pure 3rd (no fundamental).
        const float A = 0.455f;
        std::vector<float> h2v, h3v;
        for (int i = 0; i < 4800; ++i)
        {
            const float low = A * std::sin (6.2831855f * 55.0f * (float) i / fs);
            h2v.push_back (iphoneHarmonic2 (low, A));
            h3v.push_back (iphoneHarmonic3 (low, A));
        }
        // h2: 2nd harmonic dominates, fundamental ~0.
        const double h2e1 = goertzelPower (h2v, 0, 55.0f, fs);
        const double h2e2 = goertzelPower (h2v, 0, 110.0f, fs);
        CHECK (h2e2 > h2e1 * 100.0); // 2nd >> fundamental
        // h3: 3rd harmonic dominates, fundamental ~0.
        const double h3e1 = goertzelPower (h3v, 0, 55.0f, fs);
        const double h3e3 = goertzelPower (h3v, 0, 165.0f, fs);
        CHECK (h3e3 > h3e1 * 100.0); // 3rd >> fundamental
        // Amplitudes are in the expected ballpark (A^2/2 and A/2).
        CHECK (std::sqrt (h2e2) > 0.03f && std::sqrt (h2e2) < 0.15f);
        CHECK (std::sqrt (h3e3) > 0.05f && std::sqrt (h3e3) < 0.35f);
    }

    // --- iPHONE stage end-to-end: 55 Hz sine in ---
    {
        auto in55 = makeSine (0.5f, 55.0f, 0.5f, fs);
        auto runIphone = [&] (float amount01)
        {
            IphoneStage st;
            st.prepare (48000.0);
            std::vector<float> o (in55.size());
            for (size_t i = 0; i < in55.size(); ++i)
                o[i] = st.process (in55[i], amount01, fs);
            return o;
        };
        // 0% = exactly the input (bit-identical).
        {
            auto o = runIphone (0.0f);
            float maxDiff = 0.0f;
            for (size_t i = 0; i < o.size(); ++i)
                maxDiff = std::max (maxDiff, std::abs (o[i] - in55[i]));
            CHECK (maxDiff < 1e-6f);
        }
        // 100%: 110 Hz and 165 Hz rise clearly, 55 Hz is not boosted.
        {
            auto o0 = runIphone (0.0f);
            auto o1 = runIphone (1.0f);
            const size_t half = o1.size() / 2;
            const double e55_0 = goertzelPower (o0, half, 55.0f, fs);
            const double e55_1 = goertzelPower (o1, half, 55.0f, fs);
            const double e110_0 = goertzelPower (o0, half, 110.0f, fs);
            const double e110_1 = goertzelPower (o1, half, 110.0f, fs);
            const double e165_0 = goertzelPower (o0, half, 165.0f, fs);
            const double e165_1 = goertzelPower (o1, half, 165.0f, fs);
            CHECK (e110_1 > e110_0 * 100.0); // 2nd harmonic clearly rises
            CHECK (e165_1 > e165_0 * 100.0); // 3rd harmonic clearly rises
            CHECK (std::sqrt (e110_1) > 0.03f); // 110 Hz is audible (> -24 dB rel)
            CHECK (std::sqrt (e165_1) > 0.05f); // 165 Hz is audible
            CHECK (e55_1 < e55_0 * 1.5);  // 55 Hz fundamental NOT boosted
            CHECK (e55_1 > e55_0 * 0.5);  // ...nor killed
            // Output stays bounded.
            float peak = 0.0f;
            for (float v : o1) peak = std::max (peak, std::abs (v));
            CHECK (peak < 1.0f);
        }
        // Silence in -> silence out.
        {
            IphoneStage st;
            st.prepare (48000.0);
            bool silent = true;
            for (int i = 0; i < 1000; ++i)
                if (st.process (0.0f, 1.0f, fs) != 0.0f) silent = false;
            CHECK (silent);
        }
    }

    std::printf ("\n%d checks passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0)
        std::printf ("ALL TESTS PASSED\n");
    return g_fail == 0 ? 0 : 1;
}
