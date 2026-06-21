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
        float gap      = barWidth > 4.0f ? 1.0f : 0.0f;

        for (int n = 0; n < numBands; ++n)
        {
            float gain     = processor.bandGains[n].load();
            float envelope = processor.bandEnvelopes[n].load();

            float t      = float (n) / float (numBands - 1);
            auto  colour = juce::Colour::fromHSV (0.6f - t * 0.5f, 0.85f, 0.9f, 1.0f);

            float x = bounds.getX() + n * barWidth;

            float envDB     = juce::Decibels::gainToDecibels (juce::jlimit (0.0001f, 1.0f, envelope));
            float envNorm   = juce::jlimit (0.0f, 0.75f, juce::jmap (envDB, -80.0f, -20.0f, 0.0f, 0.75f));
            float envHeight = bounds.getHeight() * envNorm;

            float gainDB      = juce::Decibels::gainToDecibels (juce::jlimit (0.001f, 1.0f, gain));
            float grDB        = juce::jmin (0.0f, gainDB);
            float grAmplified = grDB * 4.0f;
            float grNorm      = juce::jlimit (0.0f, 1.0f, juce::jmap (grAmplified, -24.0f, 0.0f, 1.0f, 0.0f));
            float grHeight    = envHeight * grNorm;

            float activeHeight = envHeight - grHeight;

            colour = colour.withMultipliedBrightness (0.4f + 0.6f * envNorm / 0.75f);

            g.setColour (colour.withAlpha (0.1f));
            g.fillRect (x, bounds.getY(), barWidth - gap, bounds.getHeight());

            if (grHeight > 0.5f)
            {
                g.setColour (juce::Colour (0xffff5544).withAlpha (0.5f));
                g.fillRect (x, bounds.getBottom() - envHeight, barWidth - gap, grHeight);
            }

            g.setColour (colour);
            g.fillRect (x, bounds.getBottom() - activeHeight, barWidth - gap, activeHeight);

            if (grHeight > 1.0f)
            {
                g.setColour (juce::Colours::white.withAlpha (0.7f));
                g.fillRect (x, bounds.getBottom() - activeHeight - 1.0f, barWidth - gap, 2.0f);
            }
        }

        // Calibration status
        juce::String calStatus = processor.erbProcessor.isCalibrating ? "CALIBRATING..." : "Calibrated";
        g.setColour (processor.erbProcessor.isCalibrating ? juce::Colours::orange : juce::Colours::lightgreen);
        g.setFont (16.0f);
        g.drawText (calStatus, 10, 38, 200, 24, juce::Justification::left);

        // Diagnostics
        g.setColour (juce::Colours::white);
        g.setFont (16.0f);
        g.drawText ("In RMS: " + juce::String (processor.debugInputRMS.load(), 4) +
                    "  Out RMS: " + juce::String (processor.debugOutputRMS.load(), 4) +
                    "  Ratio: " + juce::String (processor.debugOutputRMS.load() / juce::jmax (0.0001f, processor.debugInputRMS.load()), 3),
                    10, 10, 500, 24, juce::Justification::left);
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
    juce::TextButton       recalibrateButton { "Recalibrate" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessorEditor)
};