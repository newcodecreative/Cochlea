#include "PluginProcessor.h"
#include "PluginEditor.h"

CochleaAudioProcessor::CochleaAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    audioFifo.setSize (1, fftSize);
}

CochleaAudioProcessor::~CochleaAudioProcessor() {}

void CochleaAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (sampleRate, samplesPerBlock);
    audioFifo.clear();
}

void CochleaAudioProcessor::releaseResources() {}

void CochleaAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                           juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    // Pass audio through unmodified
    for (int i = getTotalNumInputChannels(); i < getTotalNumOutputChannels(); ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    // Push samples into the FIFO for the spectrum display
    auto* channelData = buffer.getReadPointer (0);
    auto numSamples   = buffer.getNumSamples();

    int start1, size1, start2, size2;
    abstractFifo.prepareToWrite (numSamples, start1, size1, start2, size2);

    if (size1 > 0)
        audioFifo.copyFrom (0, start1, channelData, size1);
    if (size2 > 0)
        audioFifo.copyFrom (0, start2, channelData + size1, size2);

    abstractFifo.finishedWrite (size1 + size2);
}

juce::AudioProcessorEditor* CochleaAudioProcessor::createEditor()
{
    return new CochleaAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new CochleaAudioProcessor();
}