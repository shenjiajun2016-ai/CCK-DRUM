#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace DrumConstants;

//==============================================================================
DrumProcessor::DrumProcessor()
    : AudioProcessor (BusesProperties()
                         .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                         .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "Parameters", createParameterLayout())
{
    // ZERO LATENCY: the host must never delay other tracks for us.
    setLatencySamples (0);
}

DrumProcessor::~DrumProcessor() = default;

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
DrumProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto bipolarKnob = [] (const char* id, const char* name)
    {
        // Plain bipolar numbers, no units: the editor shows "+2.4".
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            juce::NormalisableRange<float> (-10.0f, 10.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int)
                {
                    char buf[32];
                    std::snprintf (buf, sizeof (buf), "%+.1f", (double) v);
                    return juce::String (buf);
                })
                .withValueFromStringFunction ([] (const juce::String& s)
                {
                    return s.getFloatValue();
                }));
    };

    auto gainDb = [] (const char* id, const char* name, float lo, float hi, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID (id, 1), name,
            juce::NormalisableRange<float> (lo, hi, 0.1f), def,
            juce::AudioParameterFloatAttributes()
                .withLabel (" dB")
                .withStringFromValueFunction ([] (float v, int)
                {
                    char buf[32];
                    std::snprintf (buf, sizeof (buf), "%+.1f", (double) v);
                    return juce::String (buf);
                })
                .withValueFromStringFunction ([] (const juce::String& s)
                {
                    return s.getFloatValue();
                }));
    };

    // --- Transient shaping: three big bipolar knobs ---
    params.push_back (bipolarKnob ("attack", "Attack"));
    params.push_back (bipolarKnob ("body", "Body"));
    params.push_back (bipolarKnob ("tail", "Tail"));

    // --- Saturation: type + drive + dry/wet ---
    // Drum Buss distortion types: Soft = waveshaping, Medium =
    // limiting, Hard = clipping with bass boost. Default Soft.
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("satType", 1), "Saturation Type",
        juce::StringArray { "Soft", "Medium", "Hard" }, 0)); // Soft
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("drive", 1), "Drive",
        juce::NormalisableRange<float> (0.0f, 100.0f, 0.5f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel (" %")
            .withStringFromValueFunction ([] (float v, int)
            {
                // The " %" label is appended by getText(), so the
                // value function must NOT add it again.
                return juce::String ((int) std::lround (v));
            })
            .withValueFromStringFunction ([] (const juce::String& s)
            {
                return s.getFloatValue();
            })));
    // DRY/WET mixes the drive path only (dry = pre-drive signal,
    // wet = saturated signal). It never touches ATTACK/BODY/TAIL.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("dryWet", 1), "Dry/Wet",
        juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel (" %")
            .withStringFromValueFunction ([] (float v, int)
            {
                // The " %" label is appended by getText(), so the
                // value function must NOT add it again.
                return juce::String ((int) std::lround (v));
            })
            .withValueFromStringFunction ([] (const juce::String& s)
            {
                return s.getFloatValue();
            })));

    // --- Levels: input, clip limiter, output ---
    // INPUT -60 dB is the effective -inf floor.
    params.push_back (gainDb ("inputGain", "Input", -60.0f, 12.0f, 0.0f));
    // CLIP: limiter ceiling, default 0 dB, down to -12 dB.
    params.push_back (gainDb ("clip", "Clip", -12.0f, 0.0f, 0.0f));
    params.push_back (gainDb ("outputGain", "Output", -60.0f, 12.0f, 0.0f));

    // --- Bypass: the single top-right switch. When on, processBlock
    // returns without touching the buffer (bit-identical). ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("bypass", 1), "Bypass", false));

    // --- Display (editor only, stored in the session like
    // CCK-Waveform): waveform window / zoom / freeze. ---
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("freeze", 1), "Freeze", false));
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("waveformWindow", 1), "Waveform Window",
        juce::StringArray { "0.5 s", "1 s", "2 s", "5 s" }, 1)); // 1 s
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID ("waveZoom", 1), "Waveform Zoom",
        juce::StringArray { "0.25x", "0.5x", "1x", "2x", "5x", "10x" }, 3)); // 2x

    // --- iPHONE psychoacoustic bass (appended last, so old
    // parameter indices never shift): adds 2nd/3rd harmonics of
    // the <120 Hz low band in the ~150-800 Hz range, so a kick is
    // audible on phone speakers that cannot reproduce sub-bass.
    // 0% = off (bit-identical), 100% = full harmonics. ---
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("iphone", 1), "iPhone",
        juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel (" %")
            .withStringFromValueFunction ([] (float v, int)
            {
                return juce::String ((int) std::lround (v));
            })
            .withValueFromStringFunction ([] (const juce::String& s)
            {
                return s.getFloatValue();
            })));

    return { params.begin(), params.end() };
}

//==============================================================================
void DrumProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    currentSampleRate = sampleRate;
    waveformFifo.reset();
    inPeakValue = outPeakValue = 0.0f;
    inPeakHold = outPeakHold = 0;
    inPeak.store (0.0f);
    outPeak.store (0.0f);
    grDb.store (0.0f);
    shaperL.prepare (sampleRate);
    shaperR.prepare (sampleRate);
    shaperL.reset();
    shaperR.reset();
    driveL.reset();
    driveR.reset();
    limiterL.reset();
    limiterR.reset();
    iphoneL.prepare (sampleRate);
    iphoneR.prepare (sampleRate);
    iphoneL.reset();
    iphoneR.reset();
}

void DrumProcessor::releaseResources() {}

bool DrumProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Stereo in -> stereo out only, so the host does not up-mix
    // a mono drum bus silently.
    return layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void DrumProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                  juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || buffer.getNumChannels() < 2)
        return;

    // BYPASS: bit-identical passthrough — do not touch the buffer.
    const bool bypassed = parameters.getRawParameterValue ("bypass") != nullptr
        && *parameters.getRawParameterValue ("bypass") > 0.5f;
    if (bypassed)
        return;

    float* left  = buffer.getWritePointer (0);
    float* right = buffer.getWritePointer (1);

    // Read parameters once per block (atomics, denormalised values).
    auto readFloat = [&] (const char* id, float fallback)
    {
        if (auto* p = parameters.getRawParameterValue (id))
            return p->load();
        return fallback;
    };
    const float attack01 = readFloat ("attack", 0.0f) / 10.0f;
    const float bodyKnob = readFloat ("body", 0.0f);
    const float tail01   = readFloat ("tail", 0.0f) / 10.0f;
    const int satTypeIdx = choiceIndexFromDenormalised (readFloat ("satType", 0.0f), 3);
    const SatType satType = static_cast<SatType> (satTypeIdx);
    const float drive01  = readFloat ("drive", 0.0f) / 100.0f;
    const float wet01    = readFloat ("dryWet", 100.0f) / 100.0f;
    const float inGain   = dbToGain (readFloat ("inputGain", 0.0f));
    const float clipDb   = readFloat ("clip", 0.0f);
    const float outGain  = dbToGain (readFloat ("outputGain", 0.0f));
    const float iphone01 = readFloat ("iphone", 0.0f) / 100.0f;
    const float fs = static_cast<float> (currentSampleRate);

    float inBlockPeak = 0.0f, outBlockPeak = 0.0f;

    for (int i = 0; i < numSamples; ++i)
    {
        // --- INPUT gain ---
        float l = left[i] * inGain;
        float r = right[i] * inGain;
        inBlockPeak = std::max ({ inBlockPeak, std::abs (l), std::abs (r) });

        // --- Transient shaping (ATTACK / BODY / TAIL) ---
        l = shaperL.process (l, attack01, bodyKnob, tail01, fs);
        r = shaperR.process (r, attack01, bodyKnob, tail01, fs);

        // --- Saturation (DRIVE) + DRY/WET mix (drive path only) ---
        const float wetL = driveL.process (l, drive01, satType, fs);
        const float wetR = driveR.process (r, drive01, satType, fs);
        l = dryWetMix (l, wetL, wet01);
        r = dryWetMix (r, wetR, wet01);

        // --- iPHONE psychoacoustic bass: 2nd/3rd harmonics of the
        // sub-bass, so the kick is audible on phone speakers.
        // 0% = exactly the input (inaudible). Runs before the
        // limiter so the added harmonics are limited like the rest.
        l = iphoneL.process (l, iphone01, fs);
        r = iphoneR.process (r, iphone01, fs);

        // --- CLIP limiter ---
        l = limiterL.process (l, clipDb, fs);
        r = limiterR.process (r, clipDb, fs);

        // --- OUTPUT gain ---
        l *= outGain;
        r *= outGain;
        outBlockPeak = std::max ({ outBlockPeak, std::abs (l), std::abs (r) });

        left[i] = l;
        right[i] = r;
    }

    // Waveform FIFO gets the OUTPUT signal, so the display shows
    // the processing changes.
    pushInterleaved (waveformFifo, waveformBuffer.data(), left, right, numSamples);

    // --- Meters: peak with ~1 s hold, then ~10 dB/s fall ---
    const float blockSeconds = static_cast<float> (numSamples) / fs;
    const float peakDecay = std::pow (10.0f, -10.0f * blockSeconds / 20.0f);
    auto updatePeak = [&] (float blockPeak, float& value, int& hold)
    {
        if (blockPeak >= value)
        {
            value = blockPeak;
            hold = static_cast<int> (currentSampleRate); // ~1 s hold
        }
        else if (hold > 0)
        {
            hold -= numSamples;
        }
        else
        {
            value *= peakDecay;
        }
    };
    updatePeak (inBlockPeak, inPeakValue, inPeakHold);
    updatePeak (outBlockPeak, outPeakValue, outPeakHold);
    inPeak.store (inPeakValue);
    outPeak.store (outPeakValue);
    // GR meter: the worse (more negative) of the two channels.
    grDb.store (std::min (limiterL.getGrDb(), limiterR.getGrDb()));
}

//==============================================================================
void DrumProcessor::pushInterleaved (juce::AbstractFifo& fifo, float* fifoBuffer,
                                     const float* left, const float* right,
                                     int numSamples)
{
    int start1, size1, start2, size2;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);
    auto writeBlock = [&] (int start, int size, int srcOffset)
    {
        for (int i = 0; i < size; ++i)
        {
            const int idx = (start + i) * 2;
            fifoBuffer[idx]     = left[srcOffset + i];
            fifoBuffer[idx + 1] = right[srcOffset + i];
        }
    };
    writeBlock (start1, size1, 0);
    if (size2 > 0)
        writeBlock (start2, size2, size1);
    fifo.finishedWrite (size1 + size2);
}

int DrumProcessor::pullWaveformSamples (float* destInterleavedLR, int maxPairs)
{
    int start1, size1, start2, size2;
    waveformFifo.prepareToRead (maxPairs, start1, size1, start2, size2);
    auto readBlock = [&] (int start, int size, int dstOffset)
    {
        for (int i = 0; i < size; ++i)
        {
            destInterleavedLR[(dstOffset + i) * 2]     = waveformBuffer[static_cast<size_t> ((start + i) * 2)];
            destInterleavedLR[(dstOffset + i) * 2 + 1] = waveformBuffer[static_cast<size_t> ((start + i) * 2 + 1)];
        }
    };
    readBlock (start1, size1, 0);
    if (size2 > 0)
        readBlock (start2, size2, size1);
    waveformFifo.finishedRead (size1 + size2);
    return size1 + size2;
}

//==============================================================================
juce::AudioProcessorEditor* DrumProcessor::createEditor()
{
    return new DrumProcessorEditor (*this);
}

//==============================================================================
void DrumProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::MemoryOutputStream stream (destData, true);
    parameters.state.writeToStream (stream);
}

void DrumProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, static_cast<size_t> (sizeInBytes));
    if (tree.isValid())
        parameters.replaceState (tree);
}

//==============================================================================
// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DrumProcessor();
}
