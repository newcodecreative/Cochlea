#include "PluginProcessor.h"
#include "PluginEditor.h"

CochleaAudioProcessor::CochleaAudioProcessor()
    : AudioProcessor (BusesProperties()
        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      forwardFFT      (fftOrder),
      analysisWindow  (fftSize, juce::dsp::WindowingFunction<float>::hann, false)
{
    for (auto& w : fftWorkBuffer) w.fill (0.0f);
    gainPerBand.fill (1.0f);
    magnitudes.fill  (0.0f);
    binGains.fill    (1.0f);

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

    monoMix.assign ((size_t) samplesPerBlock * 2, 0.0f);

    for (int ch = 0; ch < maxChannels; ++ch)
    {
        inputRingBuffer[ch].assign (fftSize, 0.0f);
        outputAccumulator[ch].assign ((size_t) fftSize + (size_t) samplesPerBlock, 0.0f);
        dryDelayBuffer[ch].assign (fftSize, 0.0f);
        fftWorkBuffer[ch].fill (0.0f);
    }

    inputRingWritePos     = 0;
    samplesUntilNextFrame = hopSize;
    outputReadPos         = 0;
    dryDelayWritePos      = 0;

    gainPerBand.fill (1.0f);
    magnitudes.fill  (0.0f);
    binGains.fill    (1.0f);
    fifoIndex         = 0;
    nextFFTBlockReady = false;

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

    const int numChannels = buffer.getNumChannels();
    const int numSamples  = buffer.getNumSamples();
    activeChannels = juce::jlimit (1, maxChannels, numChannels);

    if ((int) monoMix.size() < numSamples)
        monoMix.resize ((size_t) numSamples, 0.0f);

    // Mono sum: used only for the input meter and UI FIFO (detection is done in processFrame)
    std::fill (monoMix.begin(), monoMix.begin() + numSamples, 0.0f);
    for (int ch = 0; ch < activeChannels; ++ch)
    {
        auto* src = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            monoMix[(size_t) i] += src[i];
    }
    if (activeChannels > 1)
        for (int i = 0; i < numSamples; ++i)
            monoMix[(size_t) i] /= float (activeChannels);

    float inputRMS = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        inputRMS += monoMix[(size_t) i] * monoMix[(size_t) i];
    inputRMS = std::sqrt (inputRMS / float (juce::jmax (1, numSamples)));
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

    const int accumSize = (int) outputAccumulator[0].size();

    // STFT loop. Each channel keeps its own ring, accumulator and dry delay.
    for (int i = 0; i < numSamples; ++i)
    {
        // Capture inputs first (we overwrite the buffer with output at the end of the iteration)
        float inSample[maxChannels] = { 0.0f, 0.0f };
        for (int ch = 0; ch < activeChannels; ++ch)
        {
            inSample[ch] = buffer.getReadPointer (ch)[i];
            dryDelayBuffer[(size_t) ch][(size_t) dryDelayWritePos] = inSample[ch];
            inputRingBuffer[(size_t) ch][(size_t) inputRingWritePos] = inSample[ch];
        }
        inputRingWritePos = (inputRingWritePos + 1) % fftSize;

        --samplesUntilNextFrame;
        if (samplesUntilNextFrame == 0)
        {
            samplesUntilNextFrame = hopSize;
            processFrame();
        }

        float outSample[maxChannels] = { 0.0f, 0.0f };
        for (int ch = 0; ch < activeChannels; ++ch)
        {
            outSample[ch] = outputAccumulator[(size_t) ch][(size_t) outputReadPos];
            outputAccumulator[(size_t) ch][(size_t) outputReadPos] = 0.0f;
        }
        outputReadPos = (outputReadPos + 1) % accumSize;

        // Dry sample delayed to line up with the latency of the wet STFT output
        const int delayReadPos = (dryDelayWritePos + 1) % fftSize;
        dryDelayWritePos = (dryDelayWritePos + 1) % fftSize;

        float blend = paramBlend.load();
        blend += (1.0f - blend) * soloFade;   // solo never mixes in the dry signal
        const float trimGain = juce::Decibels::decibelsToGain (
            juce::jmap (paramOutputTrim.load(), 0.0f, 1.0f, -12.0f, 12.0f));

        for (int ch = 0; ch < activeChannels; ++ch)
        {
            const float dry = dryDelayBuffer[(size_t) ch][(size_t) delayReadPos];
            const float wet = outSample[ch];
            buffer.getWritePointer (ch)[i] = (dry * (1.0f - blend) + wet * blend) * trimGain;
        }
    }

    float outputRMS = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        outputRMS += buffer.getSample (0, i) * buffer.getSample (0, i);
    outputRMS = std::sqrt (outputRMS / float (juce::jmax (1, numSamples)));
    debugOutputRMS.store (outputRMS);
}

void CochleaAudioProcessor::processFrame()
{
    const int numBins = fftSize / 2;

    // 1. Forward FFT of each channel
    for (int ch = 0; ch < activeChannels; ++ch)
    {
        auto& work = fftWorkBuffer[(size_t) ch];
        std::fill (work.begin(), work.end(), 0.0f);

        const auto& ring = inputRingBuffer[(size_t) ch];
        for (int n = 0; n < fftSize; ++n)
            work[(size_t) n] = ring[(size_t) ((inputRingWritePos + n) % fftSize)];

        analysisWindow.multiplyWithWindowingTable (work.data(), fftSize);
        forwardFFT.performRealOnlyForwardTransform (work.data(), true);
    }

    // 2. Shared detection spectrum = FFT of the mono mix (FFT is linear, so this is the
    //    average of the channel spectra, identical to the old summed-to-mono analysis)
    const float invCh = 1.0f / float (activeChannels);
    for (int bin = 0; bin < numBins; ++bin)
    {
        float re = 0.0f, im = 0.0f;
        for (int ch = 0; ch < activeChannels; ++ch)
        {
            re += fftWorkBuffer[(size_t) ch][(size_t) (bin * 2)];
            im += fftWorkBuffer[(size_t) ch][(size_t) (bin * 2 + 1)];
        }
        re *= invCh;
        im *= invCh;
        magnitudes[(size_t) bin] = std::sqrt (re * re + im * im);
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
        bandGains[(size_t) n].store     (gainPerBand[(size_t) n]);
        bandEnvelopes[(size_t) n].store (erbProcessor.getEnvelope (n));
    }

    // 3. One gain curve, applied identically to every channel (preserves stereo image)
    computeBinGains();

    const float overlapAddNorm = (2.0f / 1.5f) * std::sqrt (2.0f);
    const int accumSize = (int) outputAccumulator[0].size();

    for (int ch = 0; ch < activeChannels; ++ch)
    {
        auto& work = fftWorkBuffer[(size_t) ch];

        for (int bin = 0; bin < numBins; ++bin)
        {
            work[(size_t) (bin * 2)]     *= binGains[(size_t) bin];
            work[(size_t) (bin * 2 + 1)] *= binGains[(size_t) bin];
        }

        forwardFFT.performRealOnlyInverseTransform (work.data());

        auto& accum = outputAccumulator[(size_t) ch];
        for (int n = 0; n < fftSize; ++n)
        {
            int writePos = (outputReadPos + n) % accumSize;
            accum[(size_t) writePos] += work[(size_t) n] * overlapAddNorm;
        }
    }
}

void CochleaAudioProcessor::computeBinGains()
{
    const int numBins = fftSize / 2;

    // Output EQ: three independent bands, design choice (not biologically derived).
    // Applied after lateral inhibition, independent of that gain chain.
    float lowGainLin  = juce::Decibels::decibelsToGain (paramLowShelf.load());
    float midGainLin  = juce::Decibels::decibelsToGain (paramMidBell.load());
    float highGainLin = juce::Decibels::decibelsToGain (paramHighShelf.load());

    constexpr float lowCornerHz  = 300.0f;
    constexpr float lowWidthHz   = 150.0f;
    constexpr float midCenterHz  = 1200.0f;
    constexpr float midQOctaves  = 1.2f;
    constexpr float highCornerHz = 6000.0f;
    constexpr float highWidthHz  = 2000.0f;

    const bool autoGain = paramAutoGain.load();

    // Band solo: fade a band-pass mask in and out (a few frames) so there are no clicks
    const int soloReq = soloBand.load();
    if (soloReq >= 0)
        soloActiveBand = juce::jlimit (0, ErbBandProcessor::numBands - 1, soloReq);
    const float soloTarget = (soloReq >= 0) ? 1.0f : 0.0f;
    soloFade += 0.35f * (soloTarget - soloFade);
    if (std::abs (soloTarget - soloFade) < 0.01f)
        soloFade = soloTarget;
    const bool applySolo = soloFade > 0.0f;

    // Removed vs remaining material, also faded to avoid clicks
    const float rawTarget = soloRemaining.load() ? 1.0f : 0.0f;
    soloModeFade += 0.35f * (rawTarget - soloModeFade);
    if (std::abs (rawTarget - soloModeFade) < 0.01f)
        soloModeFade = rawTarget;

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
        if (autoGain)
        {
            float lowerMakeup = 1.0f / juce::jmax (0.1f, erbProcessor.getAverageGain (lowerBand));
            float upperMakeup = 1.0f / juce::jmax (0.1f, erbProcessor.getAverageGain (upperBand));
            makeup = lowerMakeup * (1.0f - t) + upperMakeup * t;
            makeup = juce::jlimit (1.0f, 4.0f, makeup);
        }

        float gain = gainPerBand[(size_t) lowerBand] * (1.0f - t)
                   + gainPerBand[(size_t) upperBand] * t;

        float lowShelfT = juce::jlimit (0.0f, 1.0f,
                           (lowCornerHz + lowWidthHz - binHz) / (2.0f * lowWidthHz));
        float lowShelfGain = 1.0f + (lowGainLin - 1.0f) * lowShelfT;

        float logRatio = std::log2 (juce::jmax (binHz, 1.0f) / midCenterHz);
        float midBellT = std::exp (-(logRatio * logRatio) / (2.0f * midQOctaves * midQOctaves));
        float midBellGain = 1.0f + (midGainLin - 1.0f) * midBellT;

        float highShelfT = juce::jlimit (0.0f, 1.0f,
                            (binHz - (highCornerHz - highWidthHz)) / (2.0f * highWidthHz));
        float highShelfGain = 1.0f + (highGainLin - 1.0f) * highShelfT;

        const float processed = gain * makeup * lowShelfGain * midBellGain * highShelfGain;
        float soloMix = 1.0f;
        if (applySolo)
        {
            // Fractional band position of this bin, same axis as the gain interpolation
            const float d = std::abs (float (lowerBand) + t - float (soloActiveBand));
            const float m = (d <= 0.35f) ? 1.0f
                          : (d >= 0.65f) ? 0.0f
                          : 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * (d - 0.35f) / 0.3f);
            soloMix = m;
        }

        if (applySolo)
        {
            // Removed = (1 - gain) of the band, Remaining = gain of the band.
            // Gain here is Cochlea's reduction only (no auto-gain makeup, no output EQ),
            // so Removed + Remaining adds back up to the original band exactly.
            const float bandGain = (1.0f - gain) * (1.0f - soloModeFade) + gain * soloModeFade;
            binGains[(size_t) bin] = processed * (1.0f - soloFade) + soloFade * soloMix * bandGain;
        }
        else
        {
            binGains[(size_t) bin] = processed;
        }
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
    xml.setAttribute ("uiScale",     (double) uiScale.load());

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
    uiScale.store          (juce::jlimit (0.5f, 2.0f, (float) xml->getDoubleAttribute ("uiScale", 1.0)));
}
