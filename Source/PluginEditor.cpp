#include "PluginEditor.h"
#include <BinaryData.h>

// Default window is 90% of the design size; right-click menu scales from there.
static constexpr float kBaseScale = 0.9f;

static constexpr int PLUGIN_W = 875;
static constexpr int PLUGIN_H = 1000;

// Display area (logical: asset coords / 2)
static constexpr int DISP_X = 40;
static constexpr int DISP_Y = 101;
static constexpr int DISP_W = 700;
static constexpr int DISP_H = 800;

// Knob sizes (logical: asset size / 2)
static constexpr int MK = 80;   // main knobs 160/2
static constexpr int EK = 55;   // EQ knobs 110/2
static constexpr int TW = 25;   // toggle width
static constexpr int TH = 25;   // toggle height
static constexpr int LW = 16;   // LED width
static constexpr int LH = 16;   // LED height

// Knob centers (logical: asset coords / 2)
static constexpr int KX_INH = 105, KY_MAIN = 875;
static constexpr int KX_REA = 237;
static constexpr int KX_SPE = 375;
static constexpr int KX_DEP = 510;
static constexpr int KX_LOW = 172, KY_EQ = 946;
static constexpr int KX_MID = 307;
static constexpr int KX_HIG = 442;
static constexpr int KX_BLE = 697, KY_BLE = 940;
static constexpr int KX_OUT = 775, KY_OUT = 875;
static constexpr int KX_TOG = 603, KY_TOG = 886;
static constexpr int KX_LED = 774, KY_LED = 938;

static constexpr int KNOB_FRAMES   = 129;
static constexpr int KNOB_FRAME_W  = 210;
static constexpr int KNOB_FRAME_H  = 210;
static constexpr int BTN_FRAME_W   = 300;
static constexpr int BTN_FRAME_H   = 300;

CochleaAudioProcessorEditor::CochleaAudioProcessorEditor (CochleaAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      display (p),
      calibrateButton ("CALIBRATE")
{
    backgroundImage = juce::ImageCache::getFromMemory (
        BinaryData::COCHLEA_BG_V2_jpg, BinaryData::COCHLEA_BG_V2_jpgSize);

    knobFilmstrip = juce::ImageCache::getFromMemory (
        BinaryData::Knob103150pixFilmstrip_png,
        BinaryData::Knob103150pixFilmstrip_pngSize);

    buttonFilmstrip = juce::ImageCache::getFromMemory (
        BinaryData::ButtonOF1Filmstrip_png,
        BinaryData::ButtonOF1Filmstrip_pngSize);

    ledOnImage = juce::ImageCache::getFromMemory (
        BinaryData::CLIP_INDICATOR_ON_png,
        BinaryData::CLIP_INDICATOR_ON_pngSize);

    ledOffImage = juce::ImageCache::getFromMemory (
        BinaryData::CLIP_INDICATOR_OFF_png,
        BinaryData::CLIP_INDICATOR_OFF_pngSize);

    auto makeMain = [&] (float v) {
        return std::make_unique<CochleaKnob> (
            knobFilmstrip, KNOB_FRAMES, KNOB_FRAME_W, KNOB_FRAME_H, v);
    };
    auto makeEQ = [&] (float v) {
        return std::make_unique<CochleaKnob> (
            knobFilmstrip, KNOB_FRAMES, KNOB_FRAME_W, KNOB_FRAME_H, v);
    };

    knobInhibition = makeMain (0.5f);
    knobReach      = makeMain (0.5f);
    knobSpeed      = makeMain (0.5f);
    knobDepth      = makeMain (0.5f);
    knobBlend      = makeMain (1.0f);
    knobOutput     = makeMain (0.5f);
    knobLow        = makeEQ   (0.5f);
    knobMid        = makeEQ   (0.5f);
    knobHigh       = makeEQ   (0.5f);

    toggleAutoGain = std::make_unique<CochleaToggle> (
        buttonFilmstrip, BTN_FRAME_W, BTN_FRAME_H, true);

    ledClip = std::make_unique<CochleaLED> (ledOnImage, ledOffImage);

    knobInhibition->onValueChange = [this] (float v) { processor.paramInhibition.store (v); };
    knobReach->onValueChange      = [this] (float v) { processor.paramReach.store (v); };
    knobSpeed->onValueChange      = [this] (float v) { processor.paramSpeed.store (v); };
    knobDepth->onValueChange      = [this] (float v) { processor.paramDepth.store (v); };
    knobBlend->onValueChange      = [this] (float v) { processor.paramBlend.store (v); };
    knobOutput->onValueChange     = [this] (float v) { processor.paramOutputTrim.store (v); };
    knobLow->onValueChange        = [this] (float v) { processor.paramLowShelf.store  (juce::jmap (v, 0.0f, 1.0f, -6.0f, 6.0f)); };
    knobMid->onValueChange        = [this] (float v) { processor.paramMidBell.store   (juce::jmap (v, 0.0f, 1.0f, -6.0f, 6.0f)); };
    knobHigh->onValueChange       = [this] (float v) { processor.paramHighShelf.store (juce::jmap (v, 0.0f, 1.0f, -6.0f, 6.0f)); };
    toggleAutoGain->onStateChange = [this] (bool s)  { processor.paramAutoGain.store (s); };

    calibrateButton.setColour (juce::TextButton::buttonColourId,  juce::Colours::transparentBlack);
    calibrateButton.setColour (juce::TextButton::textColourOffId, juce::Colour (0xff888880));
    calibrateButton.setColour (juce::ComboBox::outlineColourId,   juce::Colour (0xff444440));
    calibrateButton.onClick = [this] { processor.requestCalibration.store (true); };

    // Restore saved state
    knobInhibition->setValue (processor.paramInhibition.load());
    knobReach->setValue      (processor.paramReach.load());
    knobSpeed->setValue      (processor.paramSpeed.load());
    knobDepth->setValue      (processor.paramDepth.load());
    knobBlend->setValue      (processor.paramBlend.load());
    knobOutput->setValue     (processor.paramOutputTrim.load());
    knobLow->setValue        (juce::jmap (processor.paramLowShelf.load(),  -6.0f, 6.0f, 0.0f, 1.0f));
    knobMid->setValue        (juce::jmap (processor.paramMidBell.load(),   -6.0f, 6.0f, 0.0f, 1.0f));
    knobHigh->setValue       (juce::jmap (processor.paramHighShelf.load(), -6.0f, 6.0f, 0.0f, 1.0f));
    toggleAutoGain->setState (processor.paramAutoGain.load());

    addAndMakeVisible (display);
    addAndMakeVisible (*knobInhibition);
    addAndMakeVisible (*knobReach);
    addAndMakeVisible (*knobSpeed);
    addAndMakeVisible (*knobDepth);
    addAndMakeVisible (*knobBlend);
    addAndMakeVisible (*knobOutput);
    addAndMakeVisible (*knobLow);
    addAndMakeVisible (*knobMid);
    addAndMakeVisible (*knobHigh);
    addAndMakeVisible (*toggleAutoGain);
    addAndMakeVisible (*ledClip);
    addAndMakeVisible (calibrateButton);

    startTimerHz (30);
    setScaleFactor (kBaseScale * processor.uiScale.load());
    setSize (PLUGIN_W, PLUGIN_H);
}

// Right-click anywhere on the background to pick a window size.
void CochleaAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        showScaleMenu();
}

void CochleaAudioProcessorEditor::showScaleMenu()
{
    const float current = processor.uiScale.load();

    juce::PopupMenu menu;
    menu.addSectionHeader ("Window size");

    const float scales[] = { 0.75f, 1.0f, 1.25f, 1.5f };
    for (int i = 0; i < 4; ++i)
        menu.addItem (i + 1, juce::String ((int) std::round (scales[i] * 100.0f)) + "%",
                      true, std::abs (current - scales[i]) < 0.01f);

    menu.showMenuAsync (juce::PopupMenu::Options(), [this, scales] (int result)
    {
        if (result >= 1 && result <= 4)
        {
            processor.uiScale.store (scales[result - 1]);
            setScaleFactor (kBaseScale * scales[result - 1]);
        }
    });
}

CochleaAudioProcessorEditor::~CochleaAudioProcessorEditor()
{
    stopTimer();
}

void CochleaAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (backgroundImage.isValid())
        g.drawImage (backgroundImage,
                     0, 0, PLUGIN_W, PLUGIN_H,
                     0, 0,
                     backgroundImage.getWidth(),
                     backgroundImage.getHeight());
    else
        g.fillAll (juce::Colour (0xff0a0c10));

    // Calibration status
    bool calibrating = processor.erbProcessor.isCalibrating;
    if (calibrating)
    {
        g.setFont (juce::Font (juce::FontOptions (9.0f)));
        g.setColour (juce::Colour (0xffb08030));
        g.drawText ("CALIBRATING...",
                    PLUGIN_W - 200, 26, 140, 14,
                    juce::Justification::centredRight);
    }

    // Clip LED — light up if output RMS is very high
    bool clip = processor.debugOutputRMS.load() > 0.95f;
    ledClip->setLit (clip);
}

void CochleaAudioProcessorEditor::resized()
{
    display.setBounds (0, 0, PLUGIN_W, PLUGIN_H);

    auto place = [&] (juce::Component& c, int cx, int cy, int w, int h) {
        c.setBounds (cx - w/2, cy - h/2, w, h);
    };

    place (*knobInhibition, KX_INH, KY_MAIN, MK, MK);
    place (*knobReach,      KX_REA, KY_MAIN, MK, MK);
    place (*knobSpeed,      KX_SPE, KY_MAIN, MK, MK);
    place (*knobDepth,      KX_DEP, KY_MAIN, MK, MK);
    place (*knobBlend,      KX_BLE, KY_BLE,  MK, MK);
    place (*knobOutput,     KX_OUT, KY_OUT,  MK, MK);

    place (*knobLow,  KX_LOW, KY_EQ, EK, EK);
    place (*knobMid,  KX_MID, KY_EQ, EK, EK);
    place (*knobHigh, KX_HIG, KY_EQ, EK, EK);

    place (*toggleAutoGain, KX_TOG, KY_TOG, TW, TH);
    place (*ledClip,        KX_LED, KY_LED, LW, LH);

    calibrateButton.setBounds (PLUGIN_W - 148, 22, 110, 20);
}