#pragma once

#include <JuceHeader.h>
#include "AnalyserData.h"

//==============================================================================
/**
    CCK-Drum — drum tone processor v1 (2027-01-01), AU + VST3.

    ATTACK / BODY / TAIL transient shaping + Drum Buss-style drive
    (SOFT / MEDIUM / HARD) + DRY/WET + CLIP limiter, aurora UI.

    ZERO LATENCY, BY DESIGN:
    - getLatencySamples() returns 0 and setLatencySamples(0) is called
      in the constructor. The host therefore never delays other tracks
      to compensate for this plug-in.
    - No look-ahead, no delay line, no plug-in delay compensation.
      The CLIP limiter reacts with a fast one-pole gain (0.2 ms
      attack) — it never looks ahead.
    - BYPASS is a parameter: when on, processBlock() returns without
      touching the buffer, so the audio is bit-identical.

    Thread safety:
    - Audio thread: only writes to the waveform FIFO and atomics.
    - UI thread: only reads from those FIFOs / atomics.
    - No allocation, no lock, no file / GUI call in processBlock().
*/
class DrumProcessor : public juce::AudioProcessor
{
public:
    DrumProcessor();
    ~DrumProcessor() override;

    //==========================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    //==========================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    //==========================================================================
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    //==========================================================================
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    //==========================================================================
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    // Editor (UI thread) pull API — all lock-free / atomic.
    int pullWaveformSamples (float* destInterleavedLR, int maxPairs);
    float getInPeak() const noexcept { return inPeak.load(); }
    float getOutPeak() const noexcept { return outPeak.load(); }
    float getGrDb() const noexcept { return grDb.load(); }

    juce::AudioProcessorValueTreeState& getParameters() { return parameters; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    //==========================================================================
    juce::AudioProcessorValueTreeState parameters;

    // Lock-free FIFO (audio writes, UI reads): the OUTPUT signal,
    // so the waveform shows the processing changes.
    juce::AbstractFifo waveformFifo { 16384 };
    std::array<float, 16384 * 2> waveformBuffer {}; // interleaved L/R

    // Meter state (audio thread writes atomics).
    std::atomic<float> inPeak { 0.0f };
    std::atomic<float> outPeak { 0.0f };
    std::atomic<float> grDb { 0.0f };

    // Peak hold state (audio thread only).
    float inPeakValue = 0.0f, outPeakValue = 0.0f;
    int inPeakHold = 0, outPeakHold = 0;

    double currentSampleRate = 44100.0;

    // Per-channel DSP state (audio thread only).
    DrumConstants::TransientShaper shaperL, shaperR;
    DrumConstants::DriveStage driveL, driveR;
    DrumConstants::ClipLimiter limiterL, limiterR;
    DrumConstants::IphoneStage iphoneL, iphoneR;

    void pushInterleaved (juce::AbstractFifo& fifo, float* fifoBuffer,
                          const float* left, const float* right, int numSamples);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumProcessor)
};
