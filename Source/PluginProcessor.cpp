#include "PluginProcessor.h"
#include "PluginEditor.h"

CochleaAudioProcessor::CochleaAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      forwardFFT      (fftOrder),
      analysisWindow  (fftSize, juce::dsp::WindowingFunction<float>::hann, false)
{
    fftWorkBuffer.fill (0.0f);
    gainPerBand.fill   (1.0f);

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

    inputRingBuffer.assign (fftSize, 0.0f);
    inputRingWritePos      = 0;
    samplesUntilNextFrame  = hopSize;

    outputAccumulator.assign (fftSize + samplesPerBlock, 0.0f);
    outputReadPos = 0;
    dryDelayBuffer.assign (fftSize * 2, 0.0f);
dryDelayWritePos = 0;

    frameBuffer.assign (fftSize, 0.0f);

    fftWorkBuffer.fill (0.0f);
    gainPerBand.fill   (1.0f);
    fifoIndex          = 0;
    nextFFTBlockReady  = false;

    erbProcessor.prepare (sampleRate, fftSize);

    setLatencySamples (getLatencySamples());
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

float inputRMS = 0.0f;
for (int i = 0; i < numSamples; ++i)
inputRMS += monoMix[i] * monoMix[i];
inputRMS = std::sqrt (inputRMS / float (numSamples));
debugInputRMS.store (inputRMS);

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

// STFT processing loop — also writes dry samples into delay buffer
for (int i = 0; i < numSamples; ++i)
{
// Write dry sample into delay buffer (all channels store same mono mix)
for (int ch = 0; ch < numChannels; ++ch)
dryDelayBuffer[ch * fftSize + dryDelayWritePos] = monoMix[i];

inputRingBuffer[inputRingWritePos] = monoMix[i];
inputRingWritePos = (inputRingWritePos + 1) % fftSize;

--samplesUntilNextFrame;
if (samplesUntilNextFrame == 0)
{
samplesUntilNextFrame = hopSize;
processFrame();
}

float outSample = outputAccumulator[outputReadPos];
outputAccumulator[outputReadPos] = 0.0f;
outputReadPos = (outputReadPos + 1) % (int) outputAccumulator.size();

// Read delayed dry sample — fftSize samples behind write position
// This aligns the dry signal with the latency of the wet STFT output
int delayReadPos = (dryDelayWritePos + 1) % fftSize;

dryDelayWritePos = (dryDelayWritePos + 1) % fftSize;

// Blend dry (latency-compensated) with wet, apply output trim
float blend    = paramBlend.load();
float trimGain = juce::Decibels::decibelsToGain (
juce::jmap (paramOutputTrim.load(),
  0.0f, 1.0f, -12.0f, 12.0f));

for (int ch = 0; ch < numChannels; ++ch)
{
float dry = dryDelayBuffer[ch * fftSize + delayReadPos];
float wet = outSample;
buffer.getWritePointer (ch)[i] = (dry * (1.0f - blend) + wet * blend) * trimGain;
}
}

float outputRMS = 0.0f;
for (int i = 0; i < numSamples; ++i)
outputRMS += buffer.getSample (0, i) * buffer.getSample (0, i);
outputRMS = std::sqrt (outputRMS / float (numSamples));
debugOutputRMS.store (outputRMS);
}

void CochleaAudioProcessor::processFrame()
{
    for (int n = 0; n < fftSize; ++n)
    {
        int readPos = (inputRingWritePos + n) % fftSize;
        frameBuffer[n] = inputRingBuffer[readPos];
    }

    std::fill (fftWorkBuffer.begin(), fftWorkBuffer.end(), 0.0f);
    for (int n = 0; n < fftSize; ++n)
        fftWorkBuffer[n] = frameBuffer[n];

    analysisWindow.multiplyWithWindowingTable (fftWorkBuffer.data(), fftSize);

    forwardFFT.performRealOnlyForwardTransform (fftWorkBuffer.data(), true);

    static thread_local std::array<float, fftSize / 2> magnitudes;
    for (int bin = 0; bin < fftSize / 2; ++bin)
    {
        float re = fftWorkBuffer[bin * 2];
        float im = fftWorkBuffer[bin * 2 + 1];
        magnitudes[bin] = std::sqrt (re * re + im * im);
    }
    if (requestCalibration.exchange (false))
    erbProcessor.startCalibration();

    erbProcessor.process (
        magnitudes.data(),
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

    applyGainToSpectrum();

    forwardFFT.performRealOnlyInverseTransform (fftWorkBuffer.data());

    const float overlapAddNorm = (2.0f / 1.5f) * std::sqrt (2.0f);

    for (int n = 0; n < fftSize; ++n)
    {
        int writePos = (outputReadPos + n) % (int) outputAccumulator.size();
        outputAccumulator[writePos] += fftWorkBuffer[n] * overlapAddNorm;
    }
}

void CochleaAudioProcessor::applyGainToSpectrum()
{
    int numBins = fftSize / 2;

    static thread_local std::array<float, fftSize / 2> binGains;

    // Output EQ — three independent bands, design choice (not biologically derived)
    // Applied after lateral inhibition processing, fully independent of that gain chain
    float lowGainDB  = paramLowShelf.load();
    float midGainDB  = paramMidBell.load();
    float highGainDB = paramHighShelf.load();

    float lowGainLin  = juce::Decibels::decibelsToGain (lowGainDB);
    float midGainLin  = juce::Decibels::decibelsToGain (midGainDB);
    float highGainLin = juce::Decibels::decibelsToGain (highGainDB);

    constexpr float lowCornerHz  = 300.0f;
    constexpr float lowWidthHz   = 150.0f;
    constexpr float midCenterHz  = 1200.0f;
    constexpr float midQOctaves  = 1.2f; // bandwidth in octaves
    constexpr float highCornerHz = 6000.0f;
    constexpr float highWidthHz  = 2000.0f;

    for (int bin = 0; bin < numBins; ++bin)
    {
        float binHz = (float (bin) / float (numBins)) * float (getSampleRate() / 2.0);

        int lowerBand = 0;
        for (int b = 0; b < ErbBandProcessor::numBands - 1; ++b)
        {
            if (binHz >= ErbBandProcessor::bandCenters[b] &&
                binHz <  ErbBandProcessor::bandCenters[b + 1])
            {
                lowerBand = b;
                break;
            }
            if (binHz >= ErbBandProcessor::bandCenters[ErbBandProcessor::numBands - 1])
                lowerBand = ErbBandProcessor::numBands - 2;
        }

        int upperBand = lowerBand + 1;
        float lowerHz = ErbBandProcessor::bandCenters[lowerBand];
        float upperHz = ErbBandProcessor::bandCenters[upperBand];

        float t = (upperHz > lowerHz) ? (binHz - lowerHz) / (upperHz - lowerHz) : 0.0f;
        t = juce::jlimit (0.0f, 1.0f, t);

        float makeup = 1.0f;
if (paramAutoGain.load())
{
    float lowerMakeup = 1.0f / juce::jmax (0.1f, erbProcessor.getAverageGain (lowerBand));
    float upperMakeup = 1.0f / juce::jmax (0.1f, erbProcessor.getAverageGain (upperBand));
    makeup = lowerMakeup * (1.0f - t) + upperMakeup * t;
    makeup = juce::jlimit (1.0f, 8.0f, makeup);
}

        float gain = gainPerBand[lowerBand] * (1.0f - t) + gainPerBand[upperBand] * t;

        // --- Low shelf ---
        float lowShelfT = juce::jlimit (0.0f, 1.0f,
                           (lowCornerHz + lowWidthHz - binHz) / (2.0f * lowWidthHz));
        float lowShelfGain = 1.0f + (lowGainLin - 1.0f) * lowShelfT;

        // --- Mid bell --- (Gaussian-shaped in log-frequency space)
        float logRatio = std::log2 (juce::jmax (binHz, 1.0f) / midCenterHz);
        float midBellT = std::exp (-(logRatio * logRatio) / (2.0f * midQOctaves * midQOctaves));
        float midBellGain = 1.0f + (midGainLin - 1.0f) * midBellT;

        // --- High shelf ---
        float highShelfT = juce::jlimit (0.0f, 1.0f,
                            (binHz - (highCornerHz - highWidthHz)) / (2.0f * highWidthHz));
        float highShelfGain = 1.0f + (highGainLin - 1.0f) * highShelfT;

        binGains[bin] = gain * makeup * lowShelfGain * midBellGain * highShelfGain;
    }

    for (int bin = 0; bin < numBins; ++bin)
    {
        fftWorkBuffer[bin * 2]     *= binGains[bin];
        fftWorkBuffer[bin * 2 + 1] *= binGains[bin];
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

void CochleaAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement xml ("CochleaState");

    xml.setAttribute ("inhibition",  (double) paramInhibition.load());
    xml.setAttribute ("reach",       (double) paramReach.load());
    xml.setAttribute ("speed",       (double) paramSpeed.load());
    xml.setAttribute ("depth",       (double) paramDepth.load());
    xml.setAttribute ("lowShelf",    (double) paramLowShelf.load());
    xml.setAttribute ("midBell",     (double) paramMidBell.load());
    xml.setAttribute ("highShelf",   (double) paramHighShelf.load());
    xml.setAttribute ("blend",       (double) paramBlend.load());
    xml.setAttribute ("outputTrim",  (double) paramOutputTrim.load());
    xml.setAttribute ("autoGain",    (int)    paramAutoGain.load());

    copyXmlToBinary (xml, destData);
}

void CochleaAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName ("CochleaState"))
        return;

    paramInhibition.store  ((float) xml->getDoubleAttribute ("inhibition",  0.0));
    paramReach.store       ((float) xml->getDoubleAttribute ("reach",       0.5));
    paramSpeed.store       ((float) xml->getDoubleAttribute ("speed",       0.5));
    paramDepth.store       ((float) xml->getDoubleAttribute ("depth",       0.5));
    paramLowShelf.store    ((float) xml->getDoubleAttribute ("lowShelf",    0.0));
    paramMidBell.store     ((float) xml->getDoubleAttribute ("midBell",     0.0));
    paramHighShelf.store   ((float) xml->getDoubleAttribute ("highShelf",   0.0));
    paramBlend.store       ((float) xml->getDoubleAttribute ("blend",       1.0));
    paramOutputTrim.store  ((float) xml->getDoubleAttribute ("outputTrim",  0.5));
    paramAutoGain.store    ((bool)  xml->getIntAttribute    ("autoGain",    1));
}