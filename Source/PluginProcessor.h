#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "ErbBandProcessor.h"

class CochleaAudioProcessor : public juce::AudioProcessor
{
public:
    CochleaAudioProcessor();
    ~CochleaAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    static constexpr int fftOrder = 11;
    static constexpr int fftSize  = 1 << fftOrder;

    juce::AbstractFifo abstractFifo { 1 << 15 };
    juce::AudioBuffer<float> audioFifo;

    // ERB processor
    ErbBandProcessor erbProcessor;

    // Band data for display — written by audio thread, read by UI thread
    std::array<std::atomic<float>, ErbBandProcessor::numBands> bandGains;
    std::array<std::atomic<float>, ErbBandProcessor::numBands> bandEnvelopes;

    // Diagnostics
    std::atomic<float> debugMaxInputDB { -100.0f };
    std::atomic<float> debugMinGainDB  { 0.0f };

    // Parameters
    std::atomic<float> paramInhibition { 0.5f };
    std::atomic<float> paramReach      { 0.5f };
    std::atomic<float> paramSpeed      { 0.5f };
    std::atomic<float> paramDepth      { 0.5f };

private:
    juce::dsp::FFT                      forwardFFT;
    juce::dsp::WindowingFunction<float> window;

    std::array<float, fftSize * 2> fftData;
    std::array<float, fftSize>     fifoData;
    std::array<float, ErbBandProcessor::numBands> gainPerBand;

    std::vector<float> monoMix;

    int  fifoIndex         = 0;
    bool nextFFTBlockReady = false;

    void pushSampleIntoFifo (float sample);
    void runFFTAndProcess();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessor)
};