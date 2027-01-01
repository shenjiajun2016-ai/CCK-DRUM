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

    // --- BODY EQ ---
    CHECK_NEAR (bodyGainDb (10.0f), 6.0f, 1e-6f);
    CHECK_NEAR (bodyGainDb (-10.0f), -6.0f, 1e-6f);
    CHECK_NEAR (bodyGainDb (0.0f), 0.0f, 1e-6f);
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
        // +6 dB at 250 Hz amplifies a 250 Hz sine (steady state).
        Biquad b2;
        b2.setPeaking (250.0f, 1.0f, 6.0f, fs);
        auto s250 = makeSine (0.5f, 250.0f, 0.5f, fs);
        std::vector<float> out (s250.size());
        for (size_t i = 0; i < s250.size(); ++i) out[i] = b2.process (s250[i]);
        const float ratio = sineRms (out, out.size() / 2) / sineRms (s250, s250.size() / 2);
        CHECK (ratio > 1.6f && ratio < 2.2f); // ~+6 dB = 2x
        // Coefficients are finite.
        const auto c = peakingCoeffs (250.0f, 1.0f, 6.0f, fs);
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

    // --- DRIVE pre-gain (Drum Buss: 0% = no push, 100% = +24 dB) ---
    CHECK_NEAR (drivePreGainDb (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (drivePreGainDb (1.0f), 24.0f, 1e-6f);
    CHECK_NEAR (drivePreGain (0.0f), 1.0f, 1e-6f);
    CHECK_NEAR (drivePreGain (1.0f), 15.8489f, 1e-3f);
    CHECK (drivePreGain (0.5f) > drivePreGain (0.0f) && drivePreGain (0.5f) < drivePreGain (1.0f));

    // --- Shaping curves ---
    CHECK_NEAR (shapeSoft (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (shapeMedium (0.0f), 0.0f, 1e-6f);
    CHECK_NEAR (shapeHard (0.0f), 0.0f, 1e-6f);
    CHECK (std::abs (shapeSoft (10.0f)) <= 1.0f);
    CHECK (std::abs (shapeMedium (10.0f)) <= 1.0f);
    CHECK_NEAR (shapeHard (2.0f), 1.0f, 1e-6f);
    CHECK_NEAR (shapeHard (-2.0f), -1.0f, 1e-6f);
    CHECK_NEAR (shapeHard (0.3f), 0.3f, 1e-6f);
    CHECK_NEAR (shapeMedium (1.0f), 0.5f, 1e-6f);
    // Soft is nearly linear at small levels (drive 0 stays near-dry).
    CHECK (std::abs (shapeSoft (0.1f) - 0.1f) < 0.002f);
    CHECK (std::abs (shapeMedium (0.1f) - 0.1f) < 0.01f);
    // Monotonic increasing (no foldback).
    CHECK (shapeSoft (0.5f) < shapeSoft (1.0f) && shapeSoft (1.0f) < shapeSoft (2.0f));
    CHECK (shapeMedium (0.5f) < shapeMedium (1.0f) && shapeMedium (1.0f) < shapeMedium (2.0f));
    // Medium is harder than Soft in the mids.
    CHECK (shapeMedium (1.0f) < shapeSoft (1.0f));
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
            CHECK (peak < 1.5f); // never blows up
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
        // Soft < Medium < Hard in harshness at drive 100% (measured
        // as RMS distance from the dry sine).
        auto dist = [&] (SatType type)
        {
            auto o = runStage (1.0f, type);
            double d2 = 0.0;
            for (size_t i = o.size() / 2; i < o.size(); ++i)
            {
                const float d = o[i] - in[i];
                d2 += (double) d * d;
            }
            return (float) std::sqrt (d2 / (double) (o.size() / 2));
        };
        CHECK (dist (SatType::Soft) < dist (SatType::Hard));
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

    std::printf ("\n%d checks passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0)
        std::printf ("ALL TESTS PASSED\n");
    return g_fail == 0 ? 0 : 1;
}
