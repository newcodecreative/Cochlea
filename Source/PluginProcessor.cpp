#include "PluginProcessor.h"
#include "PluginEditor.h"

CochleaAudioProcessor::CochleaAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      forwardFFT (fftOrder),
      window     (fftSize, juce::dsp::WindowingFunction<float>::hann)
{
    fftData.fill    (0.0f);
    fifoData.fill   (0.0f);
    gainPerBand.fill (1.0f);

    for (auto& g : bandGains)     g.store (1.0f);
    for (auto& e : bandEnvelopes) e.store (0.0f);
}

CochleaAudioProcessor::~CochleaAudioProcessor() {}

void CochleaAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    int fifoSize = juce::nextPowerOfTwo (juce::jmax (fftSize * 4, samplesPerBlock * 8));
    audioFifo.setSize (1, fifoSize, false, true, true);
    abstractFifo.setTotalSize (fifoSize);
    audioFifo.clear();

    monoMix.assign (samplesPerBlock * 2, 0.0f);

    fifoData.fill (0.0f);
    fftData.fill  (0.0f);
    gainPerBand.fill (1.0f);
    fifoIndex         = 0;
    nextFFTBlockReady = false;

    erbProcessor.prepare (sampleRate, fftSize);
}

void CochleaAudioProcessor::releaseResources()
{
    erbProcessor.reset();
}

bool CochleaAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;

    return true;
}

void CochleaAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    for (int i = getTotalNumInputChannels(); i < getTotalNumOutputChannels(); ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    int numChannels = buffer.getNumChannels();
    int numSamples  = buffer.getNumSamples();

    // Mix to mono
    std::fill (monoMix.begin(), monoMix.begin() + numSamples, 0.0f);
    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* src = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            monoMix[i] += src[i];
    }
    if (numChannels > 1)
        for (int i = 0; i < numSamples; ++i)
            monoMix[i] /= float (numChannels);

    // Push into UI FIFO
    int samplesToWrite = juce::jmin (numSamples, abstractFifo.getFreeSpace());
    if (samplesToWrite > 0)
    {
        int start1, size1, start2, size2;
        abstractFifo.prepareToWrite (samplesToWrite, start1, size1, start2, size2);
        if (size1 > 0) audioFifo.copyFrom (0, start1, monoMix.data(), size1);
        if (size2 > 0) audioFifo.copyFrom (0, start2, monoMix.data() + size1, size2);
        abstractFifo.finishedWrite (size1 + size2);
    }

    // Push into FFT FIFO
    for (int i = 0; i < numSamples; ++i)
        pushSampleIntoFifo (monoMix[i]);

    if (nextFFTBlockReady)
    {
        runFFTAndProcess();
        nextFFTBlockReady = false;
    }
}

void CochleaAudioProcessor::pushSampleIntoFifo (float sample)
{
    if (fifoIndex == fftSize)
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

void CochleaAudioProcessor::runFFTAndProcess()
{
    window.multiplyWithWindowingTable (fftData.data(), fftSize);
    forwardFFT.performFrequencyOnlyForwardTransform (fftData.data());

    erbProcessor.process (
        fftData.data(),
        paramInhibition.load(),
        paramReach.load(),
        paramSpeed.load(),
        paramDepth.load(),
        gainPerBand.data()
    );

    debugMaxInputDB.store (erbProcessor.lastMaxInputDB);
    debugMinGainDB.store  (erbProcessor.lastMinGainDB);

    for (int n = 0; n < ErbBandProcessor::numBands; ++n)
    {
        bandGains[n].store     (gainPerBand[n]);
        bandEnvelopes[n].store (erbProcessor.getEnvelope (n));
    }
}

juce::AudioProcessorEditor* CochleaAudioProcessor::createEditor()
{
    return new CochleaAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CochleaAudioProcessor();
}