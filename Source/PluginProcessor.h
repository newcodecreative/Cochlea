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

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr int fftOrder = 11;
    static constexpr int fftSize  = 1 << fftOrder;
    static constexpr int hopSize  = fftSize / 2;
    static constexpr int maxChannels = 2;

    juce::AbstractFifo abstractFifo { 1 << 15 };
    juce::AudioBuffer<float> audioFifo;

    ErbBandProcessor erbProcessor;

    std::array<std::atomic<float>, ErbBandProcessor::numBands> bandGains;
    std::array<std::atomic<float>, ErbBandProcessor::numBands> bandEnvelopes;

    std::atomic<float> debugMaxInputDB  { -100.0f };
    std::atomic<float> debugMinGainDB   { 0.0f };
    std::atomic<float> debugInputRMS    { 0.0f };
    std::atomic<float> debugOutputRMS   { 0.0f };

    // Main parameters
    std::atomic<float> paramInhibition { 0.5f };
    std::atomic<float> paramReach      { 0.5f };
    std::atomic<float> paramSpeed      { 0.5f };
    std::atomic<float> paramDepth      { 0.5f };

    // Output EQ
    std::atomic<float> paramLowShelf   { 0.0f };
    std::atomic<float> paramMidBell    { 0.0f };
    std::atomic<float> paramHighShelf  { 0.0f };

    // Output controls
    std::atomic<float> paramBlend      { 1.0f };
    std::atomic<float> paramOutputTrim { 0.5f };
    std::atomic<bool>  paramAutoGain   { true };
    std::atomic<bool>  requestCalibration { true };

    // Band solo: -1 = off, 0..31 = hear only that band (set by the editor while the
    // mouse is held on the dial). Never saved with the project.
    std::atomic<int>   soloBand { -1 };
    // While soloing: false = hear what Cochlea REMOVES from the band (default),
    // true = hear what REMAINS. Removed + Remaining = the original band.
    std::atomic<bool>  soloRemaining  { false };

    // Editor size multiplier chosen from the right-click menu (1.0 = default size)
    std::atomic<float> uiScale  { 1.0f };

    int getLatencySamples() const { return fftSize; }

private:
    juce::dsp::FFT                      forwardFFT;
    juce::dsp::WindowingFunction<float> analysisWindow;

    // Number of channels actually being processed (1 = mono host, 2 = stereo)
    int activeChannels = 2;

    // Per-channel audio state. Detection is shared (stereo-linked), audio is not.
    std::array<std::vector<float>, maxChannels> inputRingBuffer;
    std::array<std::vector<float>, maxChannels> outputAccumulator;
    std::array<std::vector<float>, maxChannels> dryDelayBuffer;
    std::array<std::array<float, fftSize * 2>, maxChannels> fftWorkBuffer;

    int inputRingWritePos     = 0;
    int samplesUntilNextFrame = 0;
    int outputReadPos         = 0;
    int dryDelayWritePos      = 0;

    float soloFade       = 0.0f;   // 0 = normal sound, 1 = fully soloed (smoothed per frame)
    int   soloActiveBand = 0;
    float soloModeFade   = 0.0f;   // 0 = removed material, 1 = remaining material

    // Shared detection / gain data (identical gains are applied to every channel)
    std::array<float, ErbBandProcessor::numBands> gainPerBand;
    std::array<float, fftSize / 2> magnitudes;
    std::array<float, fftSize / 2> binGains;

    std::vector<float> monoMix;   // used for input RMS meter and UI FIFO only

    int  fifoIndex         = 0;
    bool nextFFTBlockReady = false;

    void processFrame();
    void computeBinGains();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessor)
};
