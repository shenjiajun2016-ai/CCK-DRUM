#include "PluginEditor.h"
#include "AnalyserData.h"
#include <random>

using namespace DrumConstants;

//==============================================================================
// v1 palette — aurora (user locked option 10, 2027-01-01).
// BRIGHT saturated aurora washes (green / cyan / violet / pink /
// teal / fuchsia, centre alpha 0.6-0.9) over a near-black base —
// the aurora is the whole look and must stay visible on a real
// monitor; v1's ~16% alpha ribbons were invisible. Glowing
// gradient waveform (green -> cyan -> violet), coloured knobs:
// ATTACK cyan, BODY amber, TAIL magenta.
static const juce::Colour kBgTop       (0xff05070d);
static const juce::Colour kBgBottom    (0xff0a0f1e);
static const juce::Colour kFrame       (0xff35c8b8); // teal frame
static const juce::Colour kFrameDim    (0xff1e3a52);
static const juce::Colour kText        (0xfff2f7ff);
static const juce::Colour kTextMuted   (0xff9fb4d8);
static const juce::Colour kGrid        (0xff2a3a55);
static const juce::Colour kClipRed     (0xffe35a5a); // 0 dBFS gridline only
static const juce::Colour kKnobAttack  (0xff2ee6c8); // cyan
static const juce::Colour kKnobBody    (0xffffa63d); // amber
static const juce::Colour kKnobTail    (0xffff5ce1); // magenta
static const juce::Colour kKnobDrive   (0xff2ee6c8); // cyan
static const juce::Colour kKnobDryWet  (0xffb45cff); // violet
static const juce::Colour kKnobLevel   (0xff7fb4ff); // pale blue (INPUT/CLIP/OUTPUT)
static const juce::Colour kKnobIphone  (0xff4ade80); // bright green (iPHONE bass)
// Level meters: white below -6 dB, yellow -6..0 dB, red on clip.
static const juce::Colour kMeterWhite  (0xfff2f2f2);
static const juce::Colour kMeterYellow (0xffffd23f);
static const juce::Colour kMeterRed    (0xffe5484d);
static const juce::Colour kMeterTrack  (0xff0d1526);
static const juce::Colour kGrViolet    (0xffb45cff); // GR meter fill

static constexpr float kWindowCornerRadius = 14.0f;
static constexpr float kTopBarH = 52.0f;
static constexpr float kBottomBarH = 36.0f;

// Meter colour from the pure colour-code function (AnalyserData.h).
static juce::Colour meterColourForCode (int code) noexcept
{
    if (code == 2) return kMeterRed;
    if (code == 1) return kMeterYellow;
    return kMeterWhite;
}

//==============================================================================
// Rotary knob look-and-feel: coloured arc ring + dark knob body +
// indicator line. The accent colour comes from each slider's
// rotarySliderFillColourId, so one instance serves all knobs.
class AuroraKnobLookAndFeel : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPosProportional, float rotaryStartAngle,
                           float rotaryEndAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<float> ((float) x, (float) y,
                                                    (float) width, (float) height).reduced (6.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const juce::Colour accent = slider.findColour (juce::Slider::rotarySliderFillColourId);

        // Arc track (dim) + glow + filled arc (accent) + end dots.
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                           rotaryStartAngle, rotaryEndAngle, true);
        g.setColour (accent.withAlpha (0.30f));
        g.strokePath (arc, juce::PathStrokeType (4.0f));
        const float angle = rotaryStartAngle
                          + sliderPosProportional * (rotaryEndAngle - rotaryStartAngle);
        juce::Path filled;
        filled.addCentredArc (centre.x, centre.y, radius, radius, 0.0f,
                              rotaryStartAngle, angle, true);
        // Glow pass (wide, faint) under the bright core pass, so the
        // arc reads as a neon ring like the reference image.
        g.setColour (accent.withAlpha (0.30f));
        g.strokePath (filled, juce::PathStrokeType (9.0f));
        g.setColour (accent);
        g.strokePath (filled, juce::PathStrokeType (5.0f));
        auto dot = [&] (float a)
        {
            const float dx = centre.x + std::sin (a) * radius;
            const float dy = centre.y - std::cos (a) * radius;
            g.setColour (juce::Colours::white.withAlpha (0.85f));
            g.fillEllipse (dx - 2.5f, dy - 2.5f, 5.0f, 5.0f);
        };
        dot (rotaryStartAngle);
        dot (rotaryEndAngle);

        // Knob body: dark disc with a vertical sheen (glossy cap,
        // like the reference), bright rim, indicator line.
        const float kr = radius - 10.0f;
        juce::ColourGradient bodyGrad (juce::Colour (0xff232f42),
                                       centre.x, centre.y - kr,
                                       juce::Colour (0xff0a0e18),
                                       centre.x, centre.y + kr, false);
        g.setGradientFill (bodyGrad);
        g.fillEllipse (centre.x - kr, centre.y - kr, kr * 2.0f, kr * 2.0f);
        // Specular highlight, upper left of the cap.
        g.setColour (juce::Colours::white.withAlpha (0.12f));
        g.fillEllipse (centre.x - kr * 0.55f, centre.y - kr * 0.75f,
                       kr * 0.7f, kr * 0.45f);
        g.setColour (accent.withAlpha (0.85f));
        g.drawEllipse (centre.x - kr, centre.y - kr, kr * 2.0f, kr * 2.0f, 1.5f);
        g.setColour (juce::Colours::white);
        g.drawLine (juce::Line<float> (centre, centre + juce::Point<float> (
            std::sin (angle) * (kr - 4.0f), -std::cos (angle) * (kr - 4.0f))), 2.0f);
    }
};

//==============================================================================
// Brand button look-and-feel: big bold text, no button background.
class BrandLookAndFeel : public juce::LookAndFeel_V4
{
public:
    juce::Font getTextButtonFont (juce::TextButton&, int /*buttonHeight*/) override
    {
        return juce::FontOptions (20.0f, juce::Font::bold);
    }
};

//==============================================================================
DrumProcessorEditor::DrumProcessorEditor (DrumProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), apvts (p.getParameters())
{
    // Deterministic star field (fixed seed), drawn per frame.
    {
        std::mt19937 rng (20270101u);
        std::uniform_real_distribution<float> u01 (0.0f, 1.0f);
        std::uniform_real_distribution<float> phaseDist (0.0f, 6.2831855f);
        stars.reserve (140);
        for (int i = 0; i < 140; ++i)
        {
            const float a = 0.15f + u01 (rng) * 0.55f;
            const float r = 0.5f + u01 (rng) * 1.1f;
            stars.push_back ({ u01 (rng), u01 (rng), r, a,
                               phaseDist (rng),
                               1.0f + a * 5.0f,        // drift px/s: brighter = faster
                               0.2f + u01 (rng) * 0.4f }); // twinkle 0.2..0.6 Hz
        }
    }

    setOpaque (true);
    setSize (1100, 680);
    setResizable (true, true);
    getConstrainer()->setMinimumSize (760, 520);
    getConstrainer()->setMaximumSize (2200, 1400);

    sampleRateHz = p.getSampleRate() > 0 ? p.getSampleRate() : 44100.0;
    const size_t cap = static_cast<size_t> (48000 * 10); // 10 s @ 48 kHz
    waveMono.assign (cap, 0.0f);

    knobLookAndFeel = std::make_unique<AuroraKnobLookAndFeel>();
    brandLookAndFeel = std::make_unique<BrandLookAndFeel>();

    // --- BYPASS, top right: the ONLY switch there (user: the extra
    // button next to it is deleted, the switch alone is enough). ---
    bypassButton.setButtonText ("BYPASS");
    bypassButton.setClickingTogglesState (true);
    bypassButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0d1526));
    bypassButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff8a2a3a));
    bypassButton.setColour (juce::TextButton::textColourOffId, kText);
    bypassButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    bypassButton.onClick = [this]
    {
        const bool nowOn = [&]
        {
            if (auto* p = apvts.getRawParameterValue ("bypass"))
                return p->load() > 0.5f;
            return false;
        }();
        apvts.getParameterAsValue ("bypass").setValue (nowOn ? 0.0f : 1.0f);
    };
    addAndMakeVisible (bypassButton);

    // --- Waveform panel controls (top right of the display) ---
    // ComboBox onChange IS legal (CCK-Waveform v3 died on
    // Slider::onChange — a Slider has no onChange; a ComboBox does).
    // Choice writes use the denormalised INDEX itself (the v6
    // root-cause fix) — never idx/(n-1).
    auto setupCombo = [this] (juce::ComboBox& c, const char* paramId,
                              const juce::StringArray& items, int defaultIndex)
    {
        c.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff0d1526));
        c.setColour (juce::ComboBox::textColourId, kText);
        c.setColour (juce::ComboBox::outlineColourId, kFrameDim);
        for (int i = 0; i < items.size(); ++i)
            c.addItem (items[i], i + 1);
        c.setSelectedId (defaultIndex + 1, juce::dontSendNotification);
        c.onChange = [this, &c, paramId]
        {
            const int idx = c.getSelectedItemIndex();
            if (idx >= 0)
                setChoiceIndex (paramId, idx);
        };
        addAndMakeVisible (c);
    };
    setupCombo (windowCombo, "waveformWindow",
                juce::StringArray { "0.5 s", "1 s", "2 s", "5 s" }, 1); // 1 s
    setupCombo (zoomCombo, "waveZoom",
                juce::StringArray { "0.25x", "0.5x", "1x", "2x", "5x", "10x" }, 3); // 2x

    freezeButton.setButtonText ("FREEZE");
    freezeButton.setClickingTogglesState (true);
    freezeButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0d1526));
    freezeButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff5a2d8f));
    freezeButton.setColour (juce::TextButton::textColourOffId, kText);
    freezeButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    freezeButton.onClick = [this]
    {
        const bool nowOn = [&]
        {
            if (auto* p = apvts.getRawParameterValue ("freeze"))
                return p->load() > 0.5f;
            return false;
        }();
        apvts.getParameterAsValue ("freeze").setValue (nowOn ? 0.0f : 1.0f);
    };
    addAndMakeVisible (freezeButton);

    // --- Three big knobs: rotary, bipolar -10..+10, plain numbers ---
    auto setupBigKnob = [this] (juce::Slider& s, const juce::Colour& accent)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setRotaryParameters (juce::MathConstants<float>::pi * -0.75f,
                               juce::MathConstants<float>::pi * 0.75f, true);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 20);
        s.setColour (juce::Slider::textBoxTextColourId, kText);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d1526));
        s.setColour (juce::Slider::textBoxOutlineColourId, accent.withAlpha (0.5f));
        s.setColour (juce::Slider::rotarySliderFillColourId, accent);
        s.setLookAndFeel (knobLookAndFeel.get());
        // Plain bipolar numbers with a sign ("+2.4", "-3.0").
        s.textFromValueFunction = [] (double v)
        {
            char buf[32];
            std::snprintf (buf, sizeof (buf), "%+.1f", v);
            return juce::String (buf);
        };
        s.valueFromTextFunction = [] (const juce::String& text)
        {
            return (double) text.getFloatValue();
        };
        addAndMakeVisible (s);
    };
    setupBigKnob (attackSlider, kKnobAttack);
    setupBigKnob (bodySlider, kKnobBody);
    setupBigKnob (tailSlider, kKnobTail);

    // --- Saturation type buttons: SOFT / MEDIUM / HARD ---
    auto setupSatButton = [this] (juce::TextButton& b, const char* text, int index)
    {
        b.setButtonText (text);
        b.setClickingTogglesState (true);
        b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff0d1526));
        b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2a4a6a));
        b.setColour (juce::TextButton::textColourOffId, kTextMuted);
        b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        b.onClick = [this, index] { setChoiceIndex ("satType", index); };
        addAndMakeVisible (b);
    };
    setupSatButton (satSoftButton, "SOFT", 0);
    setupSatButton (satMediumButton, "MEDIUM", 1);
    setupSatButton (satHardButton, "HARD", 2);

    // --- DRIVE / DRY/WET small knobs (0..100 %) ---
    auto setupSmallKnob = [this] (juce::Slider& s, const juce::Colour& accent)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setRotaryParameters (juce::MathConstants<float>::pi * -0.75f,
                               juce::MathConstants<float>::pi * 0.75f, true);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
        s.setColour (juce::Slider::textBoxTextColourId, kText);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d1526));
        s.setColour (juce::Slider::textBoxOutlineColourId, accent.withAlpha (0.5f));
        s.setColour (juce::Slider::rotarySliderFillColourId, accent);
        s.setLookAndFeel (knobLookAndFeel.get());
        s.textFromValueFunction = [] (double v)
        {
            return juce::String ((int) std::lround (v)) + " %";
        };
        s.valueFromTextFunction = [] (const juce::String& text)
        {
            return (double) text.getFloatValue();
        };
        addAndMakeVisible (s);
    };
    setupSmallKnob (driveSlider, kKnobDrive);
    setupSmallKnob (dryWetSlider, kKnobDryWet);
    // iPHONE: same 0..100 % small-knob setup (green accent).
    setupSmallKnob (iphoneSlider, kKnobIphone);

    // --- INPUT / CLIP / OUTPUT small knobs (dB) ---
    auto setupLevelKnob = [this] (juce::Slider& s)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setRotaryParameters (juce::MathConstants<float>::pi * -0.75f,
                               juce::MathConstants<float>::pi * 0.75f, true);
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 72, 18);
        s.setColour (juce::Slider::textBoxTextColourId, kText);
        s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff0d1526));
        s.setColour (juce::Slider::textBoxOutlineColourId, kKnobLevel.withAlpha (0.5f));
        s.setColour (juce::Slider::rotarySliderFillColourId, kKnobLevel);
        s.setLookAndFeel (knobLookAndFeel.get());
        s.textFromValueFunction = [] (double v)
        {
            char buf[32];
            std::snprintf (buf, sizeof (buf), "%+.1f dB", v);
            return juce::String (buf);
        };
        s.valueFromTextFunction = [] (const juce::String& text)
        {
            return (double) text.getFloatValue();
        };
        addAndMakeVisible (s);
    };
    setupLevelKnob (inputSlider);
    setupLevelKnob (clipSlider);
    setupLevelKnob (outputSlider);

    // --- Brand button, bottom centre: "CCK-DRUM", clickable ---
    brandButton.setButtonText ("CCK-DRUM");
    brandButton.setLookAndFeel (brandLookAndFeel.get());
    brandButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0x00000000));
    brandButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0x22ffffff));
    brandButton.setColour (juce::TextButton::textColourOffId, kText);
    brandButton.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    brandButton.onClick = [this] { showAboutBox(); };
    addAndMakeVisible (brandButton);

    // --- Parameter attachments ---
    attackAttach  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "attack", attackSlider);
    bodyAttach    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "body", bodySlider);
    tailAttach    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "tail", tailSlider);
    driveAttach   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "drive", driveSlider);
    dryWetAttach  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "dryWet", dryWetSlider);
    inputAttach   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "inputGain", inputSlider);
    clipAttach    = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "clip", clipSlider);
    outputAttach  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "outputGain", outputSlider);
    iphoneAttach  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "iphone", iphoneSlider);
    // NOTE: the textFromValueFunction assignments above survive the
    // attachments (set after the controls were built, and the
    // attachments do not replace them) — the value boxes keep the
    // "+2.4" / "38 %" / "+0.0 dB" formats.

    syncControlsFromParameters();
    startTimerHz (120); // display refresh only; audio is never delayed
}

DrumProcessorEditor::~DrumProcessorEditor()
{
    stopTimer();
    brandButton.setLookAndFeel (nullptr);
    attackSlider.setLookAndFeel (nullptr);
    bodySlider.setLookAndFeel (nullptr);
    tailSlider.setLookAndFeel (nullptr);
    driveSlider.setLookAndFeel (nullptr);
    dryWetSlider.setLookAndFeel (nullptr);
    inputSlider.setLookAndFeel (nullptr);
    clipSlider.setLookAndFeel (nullptr);
    outputSlider.setLookAndFeel (nullptr);
    iphoneSlider.setLookAndFeel (nullptr);
}

//==============================================================================
void DrumProcessorEditor::showAboutBox()
{
    juce::AlertWindow::showMessageBoxAsync (
        juce::AlertWindow::InfoIcon,
        "CCK-Drum",
        "Version 1.0.0\nAuthor: CHUCKH",
        "OK", this);
}

//==============================================================================
int DrumProcessorEditor::choiceIndex (const char* paramId, int fallback,
                                      int numItems) const
{
    if (auto* p = apvts.getRawParameterValue (paramId))
        return choiceIndexFromDenormalised (p->load(), numItems);
    return fallback;
}

void DrumProcessorEditor::setChoiceIndex (const char* paramId, int index)
{
    apvts.getParameterAsValue (paramId).setValue (choiceDenormalisedFromIndex (index));
}

//==============================================================================
void DrumProcessorEditor::syncControlsFromParameters()
{
    auto isOn = [this] (const char* id)
    {
        if (auto* p = apvts.getRawParameterValue (id))
            return p->load() > 0.5f;
        return false;
    };

    windowCombo.setSelectedId (choiceIndex ("waveformWindow", 1, 4) + 1,
                               juce::dontSendNotification);
    zoomCombo.setSelectedId (choiceIndex ("waveZoom", 3, 6) + 1,
                             juce::dontSendNotification);
    freezeButton.setToggleState (isOn ("freeze"), juce::dontSendNotification);
    bypassButton.setToggleState (isOn ("bypass"), juce::dontSendNotification);

    const int sat = choiceIndex ("satType", 0, 3);
    satSoftButton.setToggleState (sat == 0, juce::dontSendNotification);
    satMediumButton.setToggleState (sat == 1, juce::dontSendNotification);
    satHardButton.setToggleState (sat == 2, juce::dontSendNotification);
}

//==============================================================================
void DrumProcessorEditor::timerCallback()
{
    animTimeSeconds += 1.0 / 120.0;

    // Shooting star: spawn every ~5-9 s, streak ~0.8 s.
    if (! meteor.active && animTimeSeconds >= meteor.nextAt)
    {
        juce::Random& rnd = juce::Random::getSystemRandom();
        const float w = (float) getWidth(), h = (float) getHeight();
        meteor.active = true;
        meteor.x = w * (0.35f + rnd.nextFloat() * 0.55f);
        meteor.y = h * rnd.nextFloat() * 0.2f;
        meteor.vx = -(260.0f + rnd.nextFloat() * 200.0f);
        meteor.vy = 130.0f + rnd.nextFloat() * 90.0f;
        meteor.life = 1.0f;
    }
    if (meteor.active)
    {
        const float dt = 1.0f / 120.0f;
        meteor.x += meteor.vx * dt;
        meteor.y += meteor.vy * dt;
        meteor.life -= dt / 0.8f;
        if (meteor.life <= 0.0f || meteor.x < -80.0f || meteor.y > (float) getHeight() + 40.0f)
        {
            meteor.active = false;
            meteor.nextAt = animTimeSeconds + 5.0 + juce::Random::getSystemRandom().nextFloat() * 4.0;
        }
    }

    syncControlsFromParameters();

    // --- Meter display state: instant attack, 20 dB/s fall ---
    {
        const float inDb = displayLevelDb (audioProcessor.getInPeak());
        const float outDb = displayLevelDb (audioProcessor.getOutPeak());
        const float dt = 1.0f / 120.0f;
        displayedInDb = (inDb >= displayedInDb) ? inDb
                        : std::max (inDb, displayedInDb - 20.0f * dt);
        displayedOutDb = (outDb >= displayedOutDb) ? outDb
                         : std::max (outDb, displayedOutDb - 20.0f * dt);
        if (displayedInDb >= inPeakHoldDb)
            inPeakHoldDb = displayedInDb;
        else
            inPeakHoldDb = std::max (displayedInDb, inPeakHoldDb - 4.0f * dt);
        if (displayedOutDb >= outPeakHoldDb)
            outPeakHoldDb = displayedOutDb;
        else
            outPeakHoldDb = std::max (displayedOutDb, outPeakHoldDb - 4.0f * dt);
        // GR: 0 = no reduction; falls back toward 0 at 20 dB/s.
        const float gr = audioProcessor.getGrDb();
        displayedGrDb = (gr <= displayedGrDb) ? gr
                        : std::min (0.0f, displayedGrDb + 20.0f * dt);
    }

    const bool frozen = [&]
    {
        if (auto* p = apvts.getRawParameterValue ("freeze"))
            return p->load() > 0.5f;
        return false;
    }();
    if (frozen)
    {
        repaint(); // stars / meteors keep moving while frozen
        return;
    }

    if (audioProcessor.getSampleRate() > 0)
        sampleRateHz = audioProcessor.getSampleRate();

    // Drain the FIFO completely every tick (mono sum of the OUTPUT
    // signal, so the display shows the processing changes).
    std::array<float, 8192 * 2> tmp {};
    int totalPulled = 0;
    for (;;)
    {
        const int n = audioProcessor.pullWaveformSamples (tmp.data(), 8192);
        if (n <= 0)
            break;
        for (int i = 0; i < n; ++i)
        {
            const float m = (tmp[static_cast<size_t> (i * 2)]
                           + tmp[static_cast<size_t> (i * 2 + 1)]) * 0.5f;
            waveMono[waveWritePos] = m;
            waveWritePos = (waveWritePos + 1) % waveMono.size();
        }
        totalPulled += n;
        if (n < 8192 || totalPulled >= 32768)
            break;
    }
    repaint();
}

//==============================================================================
void DrumProcessorEditor::resized()
{
    auto area = getLocalBounds();
    topBarArea = area.removeFromTop ((int) kTopBarH);
    bottomBarArea = area.removeFromBottom ((int) kBottomBarH);
    waveArea = area.removeFromTop (196);
    midArea = area.removeFromTop (220);
    satArea = area; // 468..644

    // Top bar: BYPASS only, top right.
    bypassButton.setBounds (topBarArea.reduced (14, 0).removeFromRight (110).withSizeKeepingCentre (110, 30));

    // Waveform panel: labels + WINDOW / ZOOM / FREEZE at the top
    // right, waveform below them.
    auto comboRow = juce::Rectangle<int> (waveArea.getX() + 14, waveArea.getY() + 14,
                                          waveArea.getWidth() - 28, 26);
    freezeButton.setBounds (comboRow.removeFromRight (96));
    comboRow.removeFromRight (10);
    zoomCombo.setBounds (comboRow.removeFromRight (104));
    comboRow.removeFromRight (10);
    windowCombo.setBounds (comboRow.removeFromRight (104));
    waveDrawArea = waveArea.reduced (8, 4);
    waveDrawArea.removeFromTop (44);

    // Mid area: three big knobs, then the INPUT/CLIP/OUTPUT column.
    auto knobY = midArea.getY() + 6;
    attackSlider.setBounds (111, knobY, 118, 140);
    bodySlider.setBounds (341, knobY, 118, 140);
    tailSlider.setBounds (571, knobY, 118, 140);
    auto rowY = midArea.getY() + 4;
    inputSlider.setBounds (782, rowY, 72, 68);
    clipSlider.setBounds (782, rowY + 72, 72, 68);
    outputSlider.setBounds (782, rowY + 144, 72, 68);
    inputRowArea  = juce::Rectangle<int> (724, rowY, 140, 68);
    clipRowArea   = juce::Rectangle<int> (724, rowY + 72, 140, 68);
    outputRowArea = juce::Rectangle<int> (724, rowY + 144, 140, 68);

    // Meters: far right edge, spanning the mid + saturation rows.
    meterArea = juce::Rectangle<int> (884, midArea.getY() + 4, 188, 392);

    // Saturation group box (x 40..740), inside the sat area.
    auto box = juce::Rectangle<int> (40, satArea.getY() + 8, 700, satArea.getHeight() - 16);
    satSoftButton.setBounds (box.getX() + 155, box.getCentreY() - 20, 108, 40);
    satMediumButton.setBounds (box.getX() + 271, box.getCentreY() - 20, 108, 40);
    satHardButton.setBounds (box.getX() + 387, box.getCentreY() - 20, 108, 40);
    driveSlider.setBounds (box.getX() + 516, box.getY() + 14, 88, 110);
    dryWetSlider.setBounds (box.getX() + 612, box.getY() + 14, 88, 110);

    // iPHONE knob: the free strip between the SATURATION box
    // (ends x 740) and the meters (start x 884), below the OUTPUT
    // row — the user's red-circled spot.
    iphoneSlider.setBounds (768, satArea.getY() + 12, 84, 100);

    // Bottom bar: brand button only, centred.
    brandButton.setBounds (bottomBarArea.withSizeKeepingCentre (240, 28));

    rebuildBackground();
}

//==============================================================================
void DrumProcessorEditor::rebuildBackground()
{
    const auto size = getLocalBounds();
    if (size.isEmpty())
        return;
    if (backgroundImage.isValid() && backgroundSize == size)
        return;
    backgroundSize = size;

    backgroundImage = juce::Image (juce::Image::ARGB,
                                   size.getWidth(), size.getHeight(), true);
    juce::Graphics g (backgroundImage);

    // Dark base.
    juce::ColourGradient bgGrad (kBgTop, { 0.0f, 0.0f },
                                 kBgBottom, { 0.0f, (float) size.getHeight() }, false);
    g.setGradientFill (bgGrad);
    g.fillAll();

    // Aurora ribbons — BRIGHT and saturated, like the locked
    // reference (option 10): green top-left, cyan centre, violet
    // top-right, pink bottom, with extra teal / fuchsia washes so
    // colour reaches the window edges. v1 used ~16% alpha and the
    // aurora was invisible on a real monitor; the aurora IS the
    // look, so the gradients are drawn bold. Readability comes
    // from the dark opaque controls sitting on top, not from
    // dimming the aurora. Each band also gets a brighter core so
    // it has a glowing heart.
    auto ribbon = [&] (juce::Point<float> centre, float radius, juce::Colour colour)
    {
        juce::ColourGradient ng (colour, centre,
                                 colour.withAlpha (0.0f),
                                 centre + juce::Point<float> (radius, 0.0f), true);
        g.setGradientFill (ng);
        g.fillEllipse (centre.x - radius, centre.y - radius,
                       radius * 2.0f, radius * 2.0f);
    };
    const float w = (float) size.getWidth(), h = (float) size.getHeight();
    ribbon ({ w * 0.20f, h * 0.08f }, w * 0.48f, juce::Colour (0xcc2eea7a)); // green, top-left
    ribbon ({ w * 0.55f, h * 0.40f }, w * 0.42f, juce::Colour (0xcc22d3ee)); // cyan, centre
    ribbon ({ w * 0.86f, h * 0.10f }, w * 0.44f, juce::Colour (0xcc8b5cf6)); // violet, top-right
    ribbon ({ w * 0.55f, h * 0.94f }, w * 0.42f, juce::Colour (0xccec4899)); // pink, bottom
    ribbon ({ w * 0.10f, h * 0.78f }, w * 0.34f, juce::Colour (0x9914b8a6)); // teal, bottom-left
    ribbon ({ w * 0.80f, h * 0.62f }, w * 0.34f, juce::Colour (0x99c026d3)); // fuchsia, mid-right
    // Bright cores.
    ribbon ({ w * 0.20f, h * 0.08f }, w * 0.20f, juce::Colour (0xe62eea7a));
    ribbon ({ w * 0.55f, h * 0.40f }, w * 0.18f, juce::Colour (0xe622d3ee));
    ribbon ({ w * 0.86f, h * 0.10f }, w * 0.19f, juce::Colour (0xe68b5cf6));
    ribbon ({ w * 0.55f, h * 0.94f }, w * 0.17f, juce::Colour (0xe6ec4899));

    // Thin teal frame + corner brackets, rounded 14 px.
    g.setColour (kFrame.withAlpha (0.35f));
    g.drawRoundedRectangle (size.toFloat().reduced (0.5f), kWindowCornerRadius, 1.0f);
    g.setColour (kFrame.withAlpha (0.65f));
    const float b = 16.0f, t = 1.5f;
    auto bracket = [&] (float x, float y, float sx, float sy)
    {
        g.drawLine (x, y, x + sx * b, y, t);
        g.drawLine (x, y, x, y + sy * b, t);
    };
    bracket (8.0f, 8.0f, 1.0f, 1.0f);
    bracket ((float) size.getWidth() - 8.0f, 8.0f, -1.0f, 1.0f);
    bracket (8.0f, (float) size.getHeight() - 8.0f, 1.0f, -1.0f);
    bracket ((float) size.getWidth() - 8.0f, (float) size.getHeight() - 8.0f, -1.0f, -1.0f);
}

//==============================================================================
void DrumProcessorEditor::drawStars (juce::Graphics& g)
{
    const float w = (float) getWidth(), h = (float) getHeight();
    const float t = (float) animTimeSeconds;
    for (const auto& s : stars)
    {
        const float x = std::fmod (s.nx * w + starDriftOffset (t, s.drift, w), w);
        const float a = starTwinkleAlpha (s.alpha, s.phase, t, s.twinkleHz);
        g.setColour (juce::Colour::fromFloatRGBA (0.85f, 0.95f, 1.0f, a));
        g.fillEllipse (x - s.radius, s.ny * h - s.radius,
                       s.radius * 2.0f, s.radius * 2.0f);
    }
}

void DrumProcessorEditor::drawMeteor (juce::Graphics& g)
{
    if (! meteor.active)
        return;
    // Head + fading tail: 4 segments, brightest and thickest at
    // the head. The tail trails behind the velocity direction.
    const juce::Point<float> head (meteor.x, meteor.y);
    const float speed = std::sqrt (meteor.vx * meteor.vx + meteor.vy * meteor.vy);
    if (speed < 1.0f)
        return;
    const juce::Point<float> dir (meteor.vx / speed, meteor.vy / speed);
    const float tailLen = 70.0f * meteor.life + 10.0f;
    for (int i = 0; i < 4; ++i)
    {
        const float f0 = (float) i / 4.0f;
        const float f1 = (float) (i + 1) / 4.0f;
        const float a = (1.0f - f0) * 0.85f * meteor.life;
        g.setColour (juce::Colour::fromFloatRGBA (0.9f, 0.95f, 1.0f, a));
        g.drawLine (juce::Line<float> (head - dir * (tailLen * f0),
                                       head - dir * (tailLen * f1)),
                    3.0f - (float) i * 0.6f);
    }
    g.setColour (juce::Colour::fromFloatRGBA (1.0f, 1.0f, 1.0f, 0.9f * meteor.life));
    g.fillEllipse (head.x - 2.5f, head.y - 2.5f, 5.0f, 5.0f);
}

//==============================================================================
void DrumProcessorEditor::paint (juce::Graphics& g)
{
    if (backgroundImage.isValid())
        g.drawImageAt (backgroundImage, 0, 0);
    else
        g.fillAll (kBgTop);

    drawStars (g);
    drawMeteor (g);

    // Top-left caption.
    g.setColour (kTextMuted);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("DRUM TONE PROCESSOR",
                juce::Rectangle<int> (20, topBarArea.getY() + 14, 300, 20),
                juce::Justification::centredLeft, true);

    // Labels above the waveform combos.
    auto comboLabel = [&] (juce::ComboBox& c, const char* text)
    {
        g.setColour (kTextMuted);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (text,
                    juce::Rectangle<int> (c.getX(), waveArea.getY() + 2,
                                          c.getWidth(), 10),
                    juce::Justification::centred, true);
    };
    comboLabel (windowCombo, "WINDOW");
    comboLabel (zoomCombo, "ZOOM");

    // "OUTPUT" tag, top left of the waveform panel (the display
    // shows the processed output signal).
    g.setColour (kTextMuted);
    g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
    g.drawText ("OUTPUT",
                juce::Rectangle<int> (waveArea.getX() + 12, waveArea.getY() + 6, 80, 14),
                juce::Justification::centredLeft, true);

    // Big knob labels under the sliders.
    auto knobLabel = [&] (juce::Slider& s, const char* text, const juce::Colour& colour)
    {
        g.setColour (colour);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (text,
                    juce::Rectangle<int> (s.getX(), s.getBottom() + 4, s.getWidth(), 18),
                    juce::Justification::centred, true);
    };
    knobLabel (attackSlider, "ATTACK", kKnobAttack);
    knobLabel (bodySlider, "BODY", kKnobBody);
    knobLabel (tailSlider, "TAIL", kKnobTail);

    // Right-column labels, left of each small knob.
    auto levelLabel = [&] (const juce::Rectangle<int>& row, const char* text)
    {
        g.setColour (kText);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        g.drawText (text,
                    juce::Rectangle<int> (row.getX(), row.getY() + 14, 56, 20),
                    juce::Justification::centredLeft, true);
    };
    levelLabel (inputRowArea, "INPUT");
    levelLabel (clipRowArea, "CLIP");
    levelLabel (outputRowArea, "OUTPUT");

    // Saturation group frame + labels.
    auto box = juce::Rectangle<int> (40, satArea.getY() + 8, 700, satArea.getHeight() - 16);
    g.setColour (kFrameDim.withAlpha (0.8f));
    g.drawRoundedRectangle (box.toFloat(), 10.0f, 1.0f);
    g.setColour (kText);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText ("SATURATION",
                juce::Rectangle<int> (box.getX() + 16, box.getCentreY() - 22, 130, 18),
                juce::Justification::centredLeft, true);
    g.setColour (kTextMuted);
    g.setFont (juce::FontOptions (10.0f));
    g.drawText ("Harmonic Character",
                juce::Rectangle<int> (box.getX() + 16, box.getCentreY() + 0, 130, 16),
                juce::Justification::centredLeft, true);
    auto smallKnobLabel = [&] (juce::Slider& s, const char* text, const juce::Colour& colour)
    {
        g.setColour (colour);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (text,
                    juce::Rectangle<int> (s.getX(), s.getBottom() + 2, s.getWidth(), 16),
                    juce::Justification::centred, true);
    };
    smallKnobLabel (driveSlider, "DRIVE", kKnobDrive);
    smallKnobLabel (dryWetSlider, "DRY/WET", kKnobDryWet);
    smallKnobLabel (iphoneSlider, "iPHONE", kKnobIphone);
    // Small caption under the iPHONE knob: what it is for.
    g.setColour (kTextMuted);
    g.setFont (juce::FontOptions (9.0f));
    g.drawText ("PHONE BASS",
                juce::Rectangle<int> (iphoneSlider.getX(), iphoneSlider.getBottom() + 18,
                                      iphoneSlider.getWidth(), 12),
                juce::Justification::centred, true);

    // Waveform + meters.
    drawWaveform (g, waveDrawArea);
    drawLevelMeters (g, meterArea);
}

//==============================================================================
void DrumProcessorEditor::drawWaveform (juce::Graphics& g, juce::Rectangle<int> area)
{
    const float windowSec = waveformWindowSeconds (choiceIndex ("waveformWindow", 1, 4));
    const float zoom = waveformZoomGain (choiceIndex ("waveZoom", 3, 6));

    const int widthPx = area.getWidth();
    if (widthPx <= 0)
        return;
    const int samples = static_cast<int> (std::min<float> (
        windowSec * static_cast<float> (sampleRateHz),
        static_cast<float> (waveMono.size())));
    if (samples > 0)
    {
        if (colMin.size() != static_cast<size_t> (widthPx))
        {
            colMin.assign (static_cast<size_t> (widthPx), 0.0f);
            colMax.assign (static_cast<size_t> (widthPx), 0.0f);
        }
        const size_t newest = waveWritePos;
        for (int x = 0; x < widthPx; ++x)
        {
            const size_t colStart = static_cast<size_t> (x) * static_cast<size_t> (samples)
                                  / static_cast<size_t> (widthPx);
            size_t colEnd = static_cast<size_t> (x + 1) * static_cast<size_t> (samples)
                          / static_cast<size_t> (widthPx);
            if (colEnd <= colStart)
                colEnd = colStart + 1;
            if (colEnd > static_cast<size_t> (samples))
                colEnd = static_cast<size_t> (samples);
            float mn = 1.0f, mx = -1.0f;
            for (size_t s = colStart; s < colEnd; ++s)
            {
                const size_t idx = (newest + waveMono.size()
                                    - static_cast<size_t> (samples) + s) % waveMono.size();
                const float v = waveMono[idx];
                mn = std::min (mn, v);
                mx = std::max (mx, v);
            }
            colMin[static_cast<size_t> (x)] = mn;
            colMax[static_cast<size_t> (x)] = mx;
        }
    }
    else
    {
        colMin.clear();
        colMax.clear();
    }

    const float centreY = area.getCentreY();
    const float halfHeight = area.getHeight() * 0.5f;

    // dB gridlines every 3 dB (CCK-Waveform convention): major lines
    // (0/-6/-12/-24/-48) brighter and labelled, in-between lines
    // faint. 0 dBFS is the red clipping line.
    for (int dbi = 0; dbi >= -48; dbi -= 3)
    {
        const float db = (float) dbi;
        const float off = waveformDbToOffset (db, zoom, halfHeight);
        if (off > halfHeight + 0.5f)
            continue;
        const bool isZero = (db == 0.0f);
        const bool major = isMajorDbGridline (db);
        g.setColour (isZero ? kClipRed.withAlpha (0.8f)
                            : kGrid.withAlpha (major ? 0.7f : 0.35f));
        g.drawLine (static_cast<float> (area.getX()), centreY - off,
                    static_cast<float> (area.getRight()), centreY - off, 1.0f);
        g.drawLine (static_cast<float> (area.getX()), centreY + off,
                    static_cast<float> (area.getRight()), centreY + off, 1.0f);
    }
    g.setColour (kGrid.withAlpha (0.35f));
    g.drawLine (static_cast<float> (area.getX()), centreY,
                static_cast<float> (area.getRight()), centreY, 1.0f);

    // Aurora gradient envelope, two passes (halo + bright core).
    // SCROLLING (not triggered): x = 0 is the oldest sample in the
    // window, x = width-1 the newest — new audio enters at the right
    // edge and older audio scrolls left, continuously.
    if (! colMin.empty() && colMin.size() == colMax.size()
        && static_cast<int> (colMin.size()) == widthPx)
    {
        auto yOf = [&] (float sample)
        {
            return centreY - waveformSampleToOffset (sample, zoom, halfHeight);
        };
        auto clampY = [&] (float y)
        {
            return std::clamp (y, static_cast<float> (area.getY()),
                               static_cast<float> (area.getBottom()));
        };
        for (int pass = 0; pass < 2; ++pass)
        {
            const float thickness = (pass == 0) ? 5.0f : 1.5f;
            const float alpha = (pass == 0) ? 0.50f : 1.0f;
            for (int x = 0; x < widthPx; ++x)
            {
                const size_t xi = static_cast<size_t> (x);
                const auto c = auroraWaveColour ((float) x / (float) std::max (widthPx - 1, 1));
                g.setColour (juce::Colour::fromFloatRGBA (c.r, c.g, c.b, alpha));
                const float px = static_cast<float> (area.getX() + x);
                g.drawLine (juce::Line<float> (px, clampY (yOf (colMax[xi])),
                                               px, clampY (yOf (colMin[xi]))), thickness);
            }
        }
    }

    // Major grid labels + readout, drawn last.
    // Anti-collision: labels must be at least 16 px apart
    // vertically; a label that would land on top of the previous
    // one is skipped (better one label fewer than two printed on
    // top of each other — at 1x zoom -24 dB and -48 dB sit only
    // ~4 px apart, which is what the v1 screenshot showed).
    int lastLabelTop = -1000;
    for (int dbi = 0; dbi >= -48; dbi -= 3)
    {
        const float db = (float) dbi;
        if (! isMajorDbGridline (db))
            continue;
        const float off = waveformDbToOffset (db, zoom, halfHeight);
        if (off > halfHeight + 0.5f)
            continue;
        const bool isZero = (db == 0.0f);
        const int labelY = static_cast<int> (std::clamp (centreY - off - 7.0f,
                                                         static_cast<float> (area.getY()),
                                                         static_cast<float> (area.getBottom() - 14)));
        if (labelY - lastLabelTop < 16)
            continue;
        lastLabelTop = labelY;
        g.setColour ((isZero ? kClipRed : kTextMuted).withAlpha (0.75f));
        g.setFont (juce::FontOptions (10.0f, isZero ? juce::Font::bold : juce::Font::plain));
        g.drawText (juce::String (dbi) + " dB",
                    juce::Rectangle<int> (area.getX() + 4, labelY, 44, 14),
                    juce::Justification::centredLeft, true);
    }
    g.setColour (kTextMuted.withAlpha (0.8f));
    g.setFont (juce::FontOptions (10.0f));
    g.drawText (juce::String (windowSec, 1) + " s  |  " + juce::String (zoom, 2) + "x  |  "
                + juce::String (sampleRateHz / 1000.0, 1) + " kHz",
                area, juce::Justification::bottomRight, true);
}

//==============================================================================
void DrumProcessorEditor::drawLevelMeters (juce::Graphics& g,
                                           juce::Rectangle<int> area)
{
    // Three vertical meters: IN (peak + hold tick), OUT (peak +
    // hold tick), CLIP GR (0 at top, -24 dB at bottom, violet fill
    // showing how much the limiter cut). IN/OUT scale is -60 dBFS
    // (bottom) to 0 dBFS (top); fill is segmented white below -6 dB,
    // yellow -6..0 dB, red on clip.
    const float labelH = 14.0f, valueH = 16.0f;
    const float barW = 16.0f;
    const float gap = 34.0f;
    const float barX0 = (float) area.getX() + 10.0f;            // IN
    const float barX1 = barX0 + barW + gap;                     // OUT
    const float barX2 = barX1 + barW + gap + 14.0f;             // GR
    const juce::Rectangle<float> barArea ((float) area.getX(),
                                          (float) area.getY() + labelH,
                                          (float) area.getWidth(),
                                          (float) area.getHeight() - labelH - valueH);
    auto yForDb = [&] (float db)
    {
        const float d = std::clamp (db, -60.0f, 0.0f);
        return barArea.getBottom() - (d + 60.0f) / 60.0f * barArea.getHeight();
    };
    auto yForGr = [&] (float grDb)
    {
        const float d = std::clamp (-grDb, 0.0f, 24.0f);
        return barArea.getY() + d / 24.0f * barArea.getHeight();
    };

    auto drawMeter = [&] (float db, float x, bool withHoldTick, float holdDb)
    {
        const juce::Rectangle<float> track (x, barArea.getY(), barW, barArea.getHeight());
        g.setColour (kMeterTrack);
        g.fillRoundedRectangle (track, 3.0f);
        if (db > -60.0f)
        {
            struct Seg { float lo, hi; juce::Colour c; };
            const Seg segs[3] = { { -60.0f, -6.0f, kMeterWhite },
                                  { -6.0f, 0.0f, kMeterYellow },
                                  { 0.0f, 3.0f, kMeterRed } };
            for (const auto& s : segs)
            {
                if (db <= s.lo)
                    continue;
                const float top = yForDb (std::min (db, s.hi));
                const float bottom = yForDb (s.lo);
                g.setColour (s.c);
                g.fillRect (juce::Rectangle<float> (x, top, barW, bottom - top));
            }
        }
        if (withHoldTick && holdDb > -60.0f)
        {
            g.setColour (juce::Colours::white);
            g.fillRect (juce::Rectangle<float> (x - 2.0f, yForDb (holdDb) - 1.0f,
                                                barW + 4.0f, 2.0f));
        }
    };
    drawMeter (displayedInDb, barX0, true, inPeakHoldDb);
    drawMeter (displayedOutDb, barX1, true, outPeakHoldDb);

    // GR meter: violet fill from the top down to the cut amount.
    {
        const juce::Rectangle<float> track (barX2, barArea.getY(), barW, barArea.getHeight());
        g.setColour (kMeterTrack);
        g.fillRoundedRectangle (track, 3.0f);
        if (displayedGrDb < -0.05f)
        {
            g.setColour (kGrViolet);
            g.fillRect (juce::Rectangle<float> (barX2, barArea.getY(), barW,
                                                yForGr (displayedGrDb) - barArea.getY()));
        }
        // 3 dB ticks on the GR scale (0 / -6 / -12 / -24 labelled).
        for (int dbi = 0; dbi >= -24; dbi -= 3)
        {
            const float y = yForGr ((float) dbi);
            const bool major = (dbi == 0 || dbi == -6 || dbi == -12 || dbi == -24);
            g.setColour (kTextMuted.withAlpha (major ? 0.7f : 0.3f));
            g.drawLine (barX2 + barW, y, barX2 + barW + (major ? 5.0f : 2.5f), y, 1.0f);
            if (major)
            {
                g.setColour (kTextMuted.withAlpha (0.75f));
                g.setFont (juce::FontOptions (8.0f));
                g.drawText (juce::String (dbi),
                            juce::Rectangle<int> ((int) (barX2 + barW + 6), (int) (y - 5.0f), 20, 10),
                            juce::Justification::centredLeft, true);
            }
        }
    }

    // 3 dB tick marks on the IN/OUT scales.
    for (int dbi = 0; dbi >= -60; dbi -= 3)
    {
        const float y = yForDb ((float) dbi);
        const bool major = isMajorDbGridline ((float) dbi);
        const float tickLen = major ? 5.0f : 2.5f;
        g.setColour (kTextMuted.withAlpha (major ? 0.7f : 0.3f));
        g.drawLine (barX0 - tickLen, y, barX0, y, 1.0f);
        g.drawLine (barX1 + barW, y, barX1 + barW + tickLen, y, 1.0f);
        if (major)
        {
            g.setColour (kTextMuted.withAlpha (0.75f));
            g.setFont (juce::FontOptions (8.0f));
            g.drawText (juce::String (dbi),
                        juce::Rectangle<int> ((int) (barX0 + barW + 1), (int) (y - 5.0f),
                                              (int) (barX1 - barX0 - barW - 2), 10),
                        juce::Justification::centred, true);
        }
    }

    // Labels above, dB values below.
    auto drawLabel = [&] (const char* text, float x, float w = 36.0f)
    {
        g.setColour (kTextMuted);
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (text,
                    juce::Rectangle<int> ((int) (x - 10.0f), area.getY(), (int) w,
                                          (int) labelH),
                    juce::Justification::centred, true);
    };
    drawLabel ("IN", barX0);
    drawLabel ("OUT", barX1);
    drawLabel ("CLIP GR", barX2, 44.0f);
    auto drawValue = [&] (float db, float x)
    {
        g.setColour (meterColourForCode (levelMeterColourCode (db)));
        g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (juce::String (db, 1),
                    juce::Rectangle<int> ((int) (x - 10.0f),
                                          (int) (area.getBottom() - valueH), 36,
                                          (int) valueH),
                    juce::Justification::centred, true);
    };
    drawValue (displayedInDb, barX0);
    drawValue (displayedOutDb, barX1);
    // GR value (negative dB, violet, not white/yellow/red).
    g.setColour (kGrViolet);
    g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
    g.drawText (juce::String (displayedGrDb, 1),
                juce::Rectangle<int> ((int) (barX2 - 10.0f),
                                      (int) (area.getBottom() - valueH), 36,
                                      (int) valueH),
                juce::Justification::centred, true);
}
