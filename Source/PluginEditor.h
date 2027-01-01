#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"

//==============================================================================
/**
    CCK-Drum — drum tone processor editor, v1 (2027-01-01).

    Aurora style, user-locked (option 10, 2027-01-01): dark background
    with green / cyan / violet / pink aurora ribbons, an ANIMATED
    starfield (stars twinkle and drift, an occasional meteor streaks
    across), a scrolling gradient drum waveform (green -> cyan ->
    violet, newest at right), three big bipolar knobs (ATTACK cyan,
    BODY amber, TAIL magenta), a framed SATURATION group (SOFT /
    MEDIUM / HARD + DRIVE + DRY/WET), INPUT / CLIP / OUTPUT on the
    right, IN / OUT / CLIP GR meters on the far right edge, one
    BYPASS switch top-right (nothing else next to it), and the brand
    "CCK-DRUM" as a clickable button at the bottom centre (pops up
    the version + author, CHUCKH).

    Layout decisions from the user (2027-01-01):
    - Big knobs rotate left (decrease) / right (increase) and show
      plain bipolar numbers ("+2.4", "-3.0") — no ms/dB units.
    - Saturation types serve DRIVE; DRY/WET is boxed with DRIVE and
      only mixes the drive path, never the three big knobs.
    - Right column is INPUT / CLIP / OUTPUT only (the DRY/WET box
      there was redundant and is deleted).
    - Waveform uses the CCK-Waveform display style with WINDOW /
      ZOOM / FREEZE at its top right, so the processing changes are
      visible. It shows the OUTPUT signal.
    - CLIP is a limiter (default 0 dB); the GR meter next to the
      output meter shows how much it cut.
*/
class DrumProcessorEditor : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit DrumProcessorEditor (DrumProcessor&);
    ~DrumProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void syncControlsFromParameters();
    void rebuildBackground();
    void showAboutBox(); // brand button -> version + author popup

    // APVTS Choice helpers (CCK-Waveform v6 root-cause fix): the
    // ValueTree holds DENORMALISED values, so a Choice is written
    // as its index and read back with rounding + clamping — never
    // idx/(n-1).
    int choiceIndex (const char* paramId, int fallback, int numItems) const;
    void setChoiceIndex (const char* paramId, int index);

    // Drawing helpers
    void drawWaveform (juce::Graphics&, juce::Rectangle<int> area);
    void drawLevelMeters (juce::Graphics&, juce::Rectangle<int> area);
    void drawStars (juce::Graphics&);
    void drawMeteor (juce::Graphics&);

    // Animated star field (CCK-Waveform v6 idea, aurora palette):
    // fixed seed, generated once; twinkle phase + drift speed per
    // star, drawn per frame from animTimeSeconds.
    struct Star
    {
        float nx, ny, radius, alpha;
        float phase;     // twinkle phase, radians
        float drift;     // horizontal drift, px per second
        float twinkleHz; // twinkle rate, 0.2..0.6 Hz
    };
    std::vector<Star> stars;
    double animTimeSeconds = 0.0; // advances 1/120 s per timer tick

    // Occasional shooting star: spawns every ~5-9 s, streaks
    // diagonally for ~0.8 s, then gone.
    struct Meteor
    {
        bool active = false;
        float x = 0.0f, y = 0.0f; // head position (px)
        float vx = 0.0f, vy = 0.0f; // velocity (px/s)
        float life = 0.0f;          // 0..1, 1 = just spawned
        double nextAt = 5.0;        // anim-time of the next spawn
    };
    Meteor meteor;

    DrumProcessor& audioProcessor;
    juce::AudioProcessorValueTreeState& apvts;

    // Custom look-and-feels (declared BEFORE the controls that use
    // them, so they outlive them).
    std::unique_ptr<juce::LookAndFeel> knobLookAndFeel;
    std::unique_ptr<juce::LookAndFeel> brandLookAndFeel;

    // --- Top bar (52 px): single BYPASS switch, top right ---
    juce::TextButton bypassButton; // toggle, bound to "bypass"

    // --- Waveform panel: WINDOW / ZOOM / FREEZE, top right ---
    juce::TextButton freezeButton;   // toggle, bound to "freeze"
    juce::ComboBox windowCombo;      // 0.5 s / 1 s / 2 s / 5 s
    juce::ComboBox zoomCombo;        // 0.25x / 0.5x / 1x / 2x / 5x / 10x

    // --- Three big knobs (rotary, bipolar -10..+10) ---
    juce::Slider attackSlider; // cyan
    juce::Slider bodySlider;   // amber
    juce::Slider tailSlider;   // magenta

    // --- Saturation group: type buttons + DRIVE + DRY/WET ---
    juce::TextButton satSoftButton, satMediumButton, satHardButton;
    juce::Slider driveSlider;  // 0..100 %
    juce::Slider dryWetSlider; // 0..100 %

    // --- Right column: INPUT / CLIP / OUTPUT (small rotary) ---
    juce::Slider inputSlider;  // -60..+12 dB
    juce::Slider clipSlider;   // -12..0 dB
    juce::Slider outputSlider; // -60..+12 dB

    // --- iPHONE psychoacoustic bass (small rotary, 0..100 %):
    // bottom right, in the free strip between the SATURATION box
    // and the meters, below the OUTPUT row (user's red circle):
    // adds 2nd/3rd harmonics of the sub-bass so the kick is
    // audible on phone speakers that cannot reproduce <150 Hz. ---
    juce::Slider iphoneSlider; // 0..100 %

    // --- Bottom bar (36 px): brand button, centred, clickable ---
    juce::TextButton brandButton; // "CCK-DRUM" -> version + author popup

    // Parameter attachments (keep the controls bound to the APVTS).
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attackAttach, bodyAttach, tailAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> driveAttach, dryWetAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> inputAttach, clipAttach, outputAttach;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> iphoneAttach;

    // --- Layout areas (computed in resized()) ---
    juce::Rectangle<int> topBarArea, waveArea, waveDrawArea, midArea, satArea, meterArea, bottomBarArea;
    juce::Rectangle<int> inputRowArea, clipRowArea, outputRowArea;

    // Cached aurora background (dark base + ribbons + frame).
    // Stars and meteors move, so they are drawn per frame.
    juce::Image backgroundImage;
    juce::Rectangle<int> backgroundSize;

    // --- Waveform history (UI thread only): mono sum of the OUTPUT
    // signal, 10 s @ 48 kHz max, scrolling (newest at right). ---
    std::vector<float> waveMono;
    size_t waveWritePos = 0;
    double sampleRateHz = 44100.0;

    // Meter display state (UI thread only): instant attack, 20 dB/s
    // fall. Floored at -60 dBFS (displayLevelDb).
    float displayedInDb = -60.0f, displayedOutDb = -60.0f;
    float displayedGrDb = 0.0f; // 0 = no reduction, negative = cutting
    float inPeakHoldDb = -60.0f, outPeakHoldDb = -60.0f;

    // Reused per-column min/max buffer (no per-frame allocation).
    std::vector<float> colMin, colMax;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumProcessorEditor)
};
