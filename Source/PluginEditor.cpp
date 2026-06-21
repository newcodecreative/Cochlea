#include "PluginEditor.h"

CochleaAudioProcessorEditor::CochleaAudioProcessorEditor (CochleaAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), spectrumDisplay (p)
{
    addAndMakeVisible (spectrumDisplay);

    addAndMakeVisible (recalibrateButton);
    recalibrateButton.onClick = [this] { processor.requestCalibration.store (true); };

    setSize (800, 300);
}

CochleaAudioProcessorEditor::~CochleaAudioProcessorEditor() {}

void CochleaAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff0d0c0b));
}

void CochleaAudioProcessorEditor::resized()
{
    spectrumDisplay.setBounds (getLocalBounds());
    recalibrateButton.setBounds (10, getHeight() - 40, 120, 30);
}