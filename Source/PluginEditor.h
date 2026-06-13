#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"

class SpectrumDisplay : public juce::Component,
                        private juce::Timer
{
public:
    SpectrumDisplay (CochleaAudioProcessor& p)
        : processor (p),
          forwardFFT (processor.fftOrder),
          window (processor.fftSize, juce::dsp::WindowingFunction<float>::hann)
    {
        fftData.resize (processor.fftSize * 2, 0.0f);
        fifoData.resize (processor.fftSize, 0.0f);
        scopeData.resize (scopeSize, 0.0f);
        startTimerHz (30);
    }

    ~SpectrumDisplay() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff0d0c0b));
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        drawFrame (g);
    }

    void resized() override {}

    void pushNextSampleIntoFifo (float sample)
    {
        if (fifoIndex == processor.fftSize)
        {
            if (!nextFFTBlockReady)
            {
                std::copy (fifoData.begin(), fifoData.end(), fftData.begin());
                nextFFTBlockReady = true;
            }
            fifoIndex = 0;
        }
        fifoData[fifoIndex++] = sample;
    }

private:
    void timerCallback() override
    {
        // Pull samples from the processor FIFO
        int available = processor.abstractFifo.getNumReady();
        int start1, size1, start2, size2;
        processor.abstractFifo.prepareToRead (available, start1, size1, start2, size2);

        for (int i = 0; i < size1; ++i)
            pushNextSampleIntoFifo (processor.audioFifo.getSample (0, start1 + i));
        for (int i = 0; i < size2; ++i)
            pushNextSampleIntoFifo (processor.audioFifo.getSample (0, start2 + i));

        processor.abstractFifo.finishedRead (size1 + size2);

        if (nextFFTBlockReady)
        {
            drawNextFrameOfSpectrum();
            nextFFTBlockReady = false;
            repaint();
        }
    }

    void drawNextFrameOfSpectrum()
    {
        window.multiplyWithWindowingTable (fftData.data(), processor.fftSize);
        forwardFFT.performFrequencyOnlyForwardTransform (fftData.data());

        auto mindB = -100.0f;
        auto maxdB =    0.0f;

        for (int i = 0; i < scopeSize; ++i)
        {
            auto skewedX = 1.0f - std::exp (std::log (1.0f - (float)i / (float)scopeSize) * 0.2f);
            auto fftIndex = juce::jlimit (0, processor.fftSize / 2,
                                          (int)(skewedX * (float)(processor.fftSize / 2)));
            auto level = juce::jmap (
                juce::jlimit (mindB, maxdB,
                    juce::Decibels::gainToDecibels (fftData[fftIndex])
                    - juce::Decibels::gainToDecibels ((float)processor.fftSize)),
                mindB, maxdB, 0.0f, 1.0f);

            scopeData[i] = level;
        }
    }

    void drawFrame (juce::Graphics& g)
    {
        auto width  = getLocalBounds().getWidth();
        auto height = getLocalBounds().getHeight();

        for (int i = 1; i < scopeSize; ++i)
        {
            // Color shifts from blue (low) to coral (high)
            float t = (float)i / (float)scopeSize;
            auto colour = juce::Colour::fromHSV (0.6f - t * 0.5f, 0.8f, 0.9f, 1.0f);
            g.setColour (colour);

            g.drawLine (
                { (float) juce::jmap (i - 1, 0, scopeSize - 1, 0, width),
                  juce::jmap (scopeData[i - 1], 0.0f, 1.0f, (float)height, 0.0f),
                  (float) juce::jmap (i,     0, scopeSize - 1, 0, width),
                  juce::jmap (scopeData[i],     0.0f, 1.0f, (float)height, 0.0f) });
        }
    }

    static constexpr int scopeSize = 512;

    CochleaAudioProcessor&                    processor;
    juce::dsp::FFT                            forwardFFT;
    juce::dsp::WindowingFunction<float>       window;

    std::vector<float> fftData;
    std::vector<float> fifoData;
    std::vector<float> scopeData;

    int  fifoIndex        = 0;
    bool nextFFTBlockReady = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SpectrumDisplay)
};

//==============================================================================
class CochleaAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    CochleaAudioProcessorEditor (CochleaAudioProcessor&);
    ~CochleaAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    CochleaAudioProcessor& processor;
    SpectrumDisplay spectrumDisplay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessorEditor)
};