#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"

class ErbSpectrumDisplay : public juce::Component,
                           private juce::Timer
{
public:
    ErbSpectrumDisplay (CochleaAudioProcessor& p) : processor (p)
    {
        startTimerHz (60);
    }

    ~ErbSpectrumDisplay() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.fillAll (juce::Colour (0xff0d0c0b));

        int   numBands = ErbBandProcessor::numBands;
        float barWidth = bounds.getWidth() / float (numBands);

        for (int n = 0; n < numBands; ++n)
        {
            float gain     = processor.bandGains[n].load();
            float envelope = processor.bandEnvelopes[n].load();

            float envDB      = juce::Decibels::gainToDecibels (juce::jlimit (0.0001f, 1.0f, envelope));
            float envNormBar = juce::jlimit (0.0f, 0.75f, juce::jmap (envDB, -80.0f, -20.0f, 0.0f, 0.75f));
float barHeight  = bounds.getHeight() * envNormBar;

            float t      = float (n) / float (numBands - 1);
            auto  colour = juce::Colour::fromHSV (0.6f - t * 0.5f, 0.85f, 0.9f, 1.0f);

            colour = colour.withMultipliedBrightness (0.6f + 0.4f * envNormBar);

            float x   = bounds.getX() + n * barWidth;
            float gap = barWidth > 4.0f ? 1.0f : 0.0f;

            g.setColour (colour);
g.fillRect (x, bounds.getBottom() - barHeight, barWidth - gap, barHeight);

g.setColour (colour.withAlpha (0.15f));
g.fillRect (x, bounds.getY(), barWidth - gap, bounds.getHeight() - barHeight);
        }
    }

    void resized() override {}

private:
    void timerCallback() override { repaint(); }
    CochleaAudioProcessor& processor;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ErbSpectrumDisplay)
};

class CochleaAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    CochleaAudioProcessorEditor (CochleaAudioProcessor&);
    ~CochleaAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    CochleaAudioProcessor& processor;
    ErbSpectrumDisplay     spectrumDisplay;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessorEditor)
};