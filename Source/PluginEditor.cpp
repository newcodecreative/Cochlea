#include "PluginEditor.h"
#include <BinaryData.h>

static constexpr int PLUGIN_W  = 875;
static constexpr int PLUGIN_H  = 1000;

static constexpr int DISP_X    = 26;
static constexpr int DISP_Y    = 148;
static constexpr int DISP_W    = 822;
static constexpr int DISP_H    = 422;

static constexpr int DOT_Y     = 578;
static constexpr int DOT_H     = 15;

// Main knob centers (asset coords / 2)
static constexpr int KX_INH    = 128;
static constexpr int KX_REA    = 334;
static constexpr int KX_SPE    = 537;
static constexpr int KX_DEP    = 745;
static constexpr int KY_MAIN   = 713;

// EQ knob centers (asset coords / 2)
static constexpr int KX_LOW    = 164;
static constexpr int KX_MID    = 436;
static constexpr int KX_HIGH   = 709;
static constexpr int KY_EQ     = 859;

// New controls (asset coords / 2)
static constexpr int KX_AUTOGAIN = 94;
static constexpr int KX_OUTPUT   = 163;
static constexpr int KX_BLEND    = 237;
static constexpr int KY_NEW      = 956;

// Knob sizes (logical)
static constexpr int MAIN_KSZ  = 100;
static constexpr int EQ_KSZ    = 62;
static constexpr int SM_KSZ    = 37;  // 75px asset / 2

// Toggle size (asset coords / 2)
static constexpr int TOG_W     = 17;  // 35px / 2
static constexpr int TOG_H     = 20;  // 41px / 2

CochleaAudioProcessorEditor::CochleaAudioProcessorEditor (CochleaAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processor (p),
      display (p),
      recalibrateButton ("Recalibrate")
{
    backgroundImage = juce::ImageCache::getFromMemory (
        BinaryData::COCHLEA_BG_jpg, BinaryData::COCHLEA_BG_jpgSize);

    mainKnobImage = juce::ImageCache::getFromMemory (
        BinaryData::Main_Knob_png, BinaryData::Main_Knob_pngSize);

    eqKnobImage = juce::ImageCache::getFromMemory (
        BinaryData::Mix_Knob_png, BinaryData::Mix_Knob_pngSize);

    dotOffImage = juce::ImageCache::getFromMemory (
        BinaryData::dot_off_png, BinaryData::dot_off_pngSize);

    dotOnImage = juce::ImageCache::getFromMemory (
        BinaryData::dot_on_png, BinaryData::dot_on_pngSize);

    autoGainOffImage = juce::ImageCache::getFromMemory (
        BinaryData::autogain_off_png, BinaryData::autogain_off_pngSize);

    autoGainOnImage = juce::ImageCache::getFromMemory (
        BinaryData::autogain_on_png, BinaryData::autogain_on_pngSize);

    // Scale images
    mainKnobImage = mainKnobImage.rescaled (MAIN_KSZ, MAIN_KSZ,
                                            juce::Graphics::highResamplingQuality);
    eqKnobImage   = eqKnobImage.rescaled   (EQ_KSZ,   EQ_KSZ,
                                            juce::Graphics::highResamplingQuality);
    smKnobImage   = juce::ImageCache::getFromMemory (
                        BinaryData::Mix_Knob_png, BinaryData::Mix_Knob_pngSize)
                        .rescaled (SM_KSZ, SM_KSZ, juce::Graphics::highResamplingQuality);
    dotOffImage   = dotOffImage.rescaled (15, 15, juce::Graphics::highResamplingQuality);
    dotOnImage    = dotOnImage.rescaled  (15, 15, juce::Graphics::highResamplingQuality);

    const juce::Colour orange = juce::Colour (0xffa33f1c);
    const juce::Colour teal   = juce::Colour (0xff357c8d);

    // Main knobs
    knobInhibition = std::make_unique<CochleaKnob> (mainKnobImage, orange, 0.5f);
    knobReach      = std::make_unique<CochleaKnob> (mainKnobImage, teal,   0.5f);
    knobSpeed      = std::make_unique<CochleaKnob> (mainKnobImage, teal,   0.5f);
    knobDepth      = std::make_unique<CochleaKnob> (mainKnobImage, teal,   0.5f);

    // EQ knobs
    knobLow  = std::make_unique<CochleaKnob> (eqKnobImage, orange, 0.5f);
    knobMid  = std::make_unique<CochleaKnob> (eqKnobImage, orange, 0.5f);
    knobHigh = std::make_unique<CochleaKnob> (eqKnobImage, orange, 0.5f);

    // New small knobs
    knobOutput = std::make_unique<CochleaKnob> (smKnobImage, orange, 0.5f);
    knobBlend  = std::make_unique<CochleaKnob> (smKnobImage, teal,   1.0f);

    // Auto gain toggle
    toggleAutoGain = std::make_unique<CochleaToggle> (
        autoGainOffImage, autoGainOnImage, true);

    dotRow = std::make_unique<CochleaDotRow> (p, dotOffImage, dotOnImage);

    // Callbacks
    knobInhibition->onValueChange = [this] (float v)
        { processor.paramInhibition.store (v); };
    knobReach->onValueChange = [this] (float v)
        { processor.paramReach.store (v); };
    knobSpeed->onValueChange = [this] (float v)
        { processor.paramSpeed.store (v); };
    knobDepth->onValueChange = [this] (float v)
        { processor.paramDepth.store (v); };
    knobLow->onValueChange = [this] (float v)
        { processor.paramLowShelf.store  (juce::jmap (v, 0.0f, 1.0f, -6.0f, 6.0f)); };
    knobMid->onValueChange = [this] (float v)
        { processor.paramMidBell.store   (juce::jmap (v, 0.0f, 1.0f, -6.0f, 6.0f)); };
    knobHigh->onValueChange = [this] (float v)
        { processor.paramHighShelf.store (juce::jmap (v, 0.0f, 1.0f, -6.0f, 6.0f)); };
    knobOutput->onValueChange = [this] (float v)
        { processor.paramOutputTrim.store (v); };
    knobBlend->onValueChange = [this] (float v)
        { processor.paramBlend.store (v); };
    toggleAutoGain->onStateChange = [this] (bool state)
        { processor.paramAutoGain.store (state); };

    // Recalibrate button
    recalibrateButton.setColour (juce::TextButton::buttonColourId,
                                 juce::Colours::transparentBlack);
    recalibrateButton.setColour (juce::TextButton::textColourOffId,
                                 juce::Colour (0xff888780));
    recalibrateButton.setColour (juce::ComboBox::outlineColourId,
                                 juce::Colour (0xff444441));
    recalibrateButton.onClick = [this]
        { processor.requestCalibration.store (true); };

    addAndMakeVisible (display);
    addAndMakeVisible (*dotRow);
    addAndMakeVisible (*knobInhibition);
    addAndMakeVisible (*knobReach);
    addAndMakeVisible (*knobSpeed);
    addAndMakeVisible (*knobDepth);
    addAndMakeVisible (*knobLow);
    addAndMakeVisible (*knobMid);
    addAndMakeVisible (*knobHigh);
    addAndMakeVisible (*knobOutput);
    addAndMakeVisible (*knobBlend);
    addAndMakeVisible (*toggleAutoGain);
    addAndMakeVisible (recalibrateButton);
// Restore knob positions from current processor state
knobInhibition->setValue (processor.paramInhibition.load());
knobReach->setValue      (processor.paramReach.load());
knobSpeed->setValue      (processor.paramSpeed.load());
knobDepth->setValue      (processor.paramDepth.load());
knobLow->setValue        (juce::jmap (processor.paramLowShelf.load(),  -6.0f, 6.0f, 0.0f, 1.0f));
knobMid->setValue        (juce::jmap (processor.paramMidBell.load(),   -6.0f, 6.0f, 0.0f, 1.0f));
knobHigh->setValue       (juce::jmap (processor.paramHighShelf.load(), -6.0f, 6.0f, 0.0f, 1.0f));
knobOutput->setValue     (processor.paramOutputTrim.load());
knobBlend->setValue      (processor.paramBlend.load());
toggleAutoGain->setState (processor.paramAutoGain.load());
    startTimerHz (30);
    setSize (PLUGIN_W, PLUGIN_H);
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
        g.fillAll (juce::Colour (0xff0d0c0b));

    bool calibrating = processor.erbProcessor.isCalibrating;
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.setColour (calibrating ? juce::Colour (0xffEF9F27)
                             : juce::Colour (0xff639922));
    g.drawText (calibrating ? "CALIBRATING..." : "Calibrated",
                PLUGIN_W - 130, 50, 110, 16,
                juce::Justification::centred);
}

void CochleaAudioProcessorEditor::resized()
{
    display.setBounds (DISP_X, DISP_Y, DISP_W, DISP_H);
    dotRow->setBounds (DISP_X, DOT_Y,  DISP_W, DOT_H);

    knobInhibition->setBounds (KX_INH - MAIN_KSZ/2, KY_MAIN - MAIN_KSZ/2, MAIN_KSZ, MAIN_KSZ);
    knobReach->setBounds      (KX_REA - MAIN_KSZ/2, KY_MAIN - MAIN_KSZ/2, MAIN_KSZ, MAIN_KSZ);
    knobSpeed->setBounds      (KX_SPE - MAIN_KSZ/2, KY_MAIN - MAIN_KSZ/2, MAIN_KSZ, MAIN_KSZ);
    knobDepth->setBounds      (KX_DEP - MAIN_KSZ/2, KY_MAIN - MAIN_KSZ/2, MAIN_KSZ, MAIN_KSZ);

    knobLow->setBounds  (KX_LOW  - EQ_KSZ/2, KY_EQ - EQ_KSZ/2, EQ_KSZ, EQ_KSZ);
    knobMid->setBounds  (KX_MID  - EQ_KSZ/2, KY_EQ - EQ_KSZ/2, EQ_KSZ, EQ_KSZ);
    knobHigh->setBounds (KX_HIGH - EQ_KSZ/2, KY_EQ - EQ_KSZ/2, EQ_KSZ, EQ_KSZ);

    toggleAutoGain->setBounds (KX_AUTOGAIN - TOG_W/2, KY_NEW - TOG_H/2, TOG_W, TOG_H);
    knobOutput->setBounds     (KX_OUTPUT   - SM_KSZ/2, KY_NEW - SM_KSZ/2, SM_KSZ, SM_KSZ);
    knobBlend->setBounds      (KX_BLEND    - SM_KSZ/2, KY_NEW - SM_KSZ/2, SM_KSZ, SM_KSZ);

    recalibrateButton.setBounds (PLUGIN_W - 130, 24, 110, 22);
}