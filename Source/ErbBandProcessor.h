#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <cmath>

/**
 * ErbBandProcessor
 *
 * Implements a lateral inhibition network across 32 ERB-spaced frequency bands.
 *
 * Biological basis:
 * Band center frequencies derived from Glasberg & Moore (1990),
 * "Derivation of auditory filter shapes from notched-noise data,"
 * Hearing Research, 47, 103-138.
 *
 * Inhibition weights derived from excitation pattern data in:
 * Moore & Glasberg (1983), "Suggested formulae for calculating auditory-filter
 * bandwidths and excitation patterns," JASA, 74(3), 750-753.
 *
 * Weight designations:
 * - w0 (own band): Scientifically grounded
 * - w_above / w_below: Informed approximation — asymmetric falloff rates
 *   reflect upward spread of masking (~10 dB/Bark high side, ~27 dB/Bark low side)
 *   translated to linear weight ratios. Not direct transcriptions of the data.
 *
 * Makeup gain calibration:
 * Design choice, not biologically derived. Converges quickly (~2 sec) when
 * triggered, then freezes — avoiding a continuously-adapting gain that would
 * create an audible, unpredictable "ramp" during normal listening.
 */

class ErbBandProcessor
{
public:
    static constexpr int numBands = 32;

    static constexpr std::array<float, numBands> bandCenters =
    {
         20.0f,   57.9f,  101.6f,  152.0f,
        210.1f,  277.0f,  354.1f,  442.9f,
        545.3f,  663.3f,  799.3f,  956.0f,
       1136.7f, 1344.8f, 1584.7f, 1861.1f,
       2179.7f, 2546.8f, 2969.9f, 3457.5f,
       4019.4f, 4666.9f, 5413.2f, 6273.2f,
       7264.3f, 8406.5f, 9722.8f,11239.8f,
      12988.0f,15002.6f,17324.4f,20000.0f
    };

    ErbBandProcessor() = default;

    void prepare (double sampleRate, int fftSize)
    {
        currentSampleRate = sampleRate;
        currentFftSize    = fftSize;

        computeBandBinRanges (fftSize, sampleRate);

        envelopes.fill      (0.0f);
        gainReduction.fill  (0.0f);
        smoothedGain.fill   (1.0f);
        avgGainHistory.fill (1.0f);

        lastMinGainDB  = 0.0f;
        lastMaxInputDB = -100.0f;

        isCalibrating = false;
        calibrationFramesRemaining = 0;
    }

    /**
     * Process one FFT magnitude frame.
     */
    void process (const float* fftMagnitudes,
                  float inhibitionParam,
                  float reachParam,
                  float speedParam,
                  float depthParam,
                  float* outGainPerBand)
    {
        // --- Step 1: Measure per-band envelope ---
        float envAttackMs  = 2.0f;
        float envReleaseMs = 20.0f + (1.0f - speedParam) * 80.0f;
        float envAttackCoeff  = std::exp (-1.0f / (43.0f * envAttackMs  / 1000.0f));
        float envReleaseCoeff = std::exp (-1.0f / (43.0f * envReleaseMs / 1000.0f));

        for (int n = 0; n < numBands; ++n)
        {
            float bandEnergy = computeBandEnergy (fftMagnitudes, n);
            float coeff = (bandEnergy > envelopes[n]) ? envAttackCoeff : envReleaseCoeff;
            envelopes[n] = coeff * envelopes[n] + (1.0f - coeff) * bandEnergy;
        }

        // --- Step 2: Lateral inhibition network ---
        const float w0       = 1.0f;
        const float wAbove1  = 0.30f;
        const float wAbove2  = 0.09f;
        const float wAbove3  = 0.03f;
        const float wBelow1  = 0.05f;
        const float wBelow2  = 0.002f;

        int reachTiers = (reachParam < 0.33f) ? 1 : (reachParam < 0.66f) ? 2 : 3;

        float frameMaxInputDB = -100.0f;
        float frameMinGainDB  = 0.0f;

        for (int n = 0; n < numBands; ++n)
        {
            float weightSum  = w0;
            float inhibition = w0 * envelopes[n];

            if (reachTiers >= 1 && n + 1 < numBands)
                { inhibition += wAbove1 * envelopes[n+1]; weightSum += wAbove1; }
            if (reachTiers >= 2 && n + 2 < numBands)
                { inhibition += wAbove2 * envelopes[n+2]; weightSum += wAbove2; }
            if (reachTiers >= 3 && n + 3 < numBands)
                { inhibition += wAbove3 * envelopes[n+3]; weightSum += wAbove3; }

            if (reachTiers >= 1 && n - 1 >= 0)
                { inhibition += wBelow1 * envelopes[n-1]; weightSum += wBelow1; }
            if (reachTiers >= 2 && n - 2 >= 0)
                { inhibition += wBelow2 * envelopes[n-2]; weightSum += wBelow2; }

            inhibition /= weightSum;

            float ownOnly = envelopes[n];
            inhibition = ownOnly + inhibitionParam * (inhibition - ownOnly);

            // --- Step 3: Gain curve ---
            float threshdB        = 10.0f;
            float ratio             = 3.0f;
            float kneeWidthdB       = 10.0f;
            float maxReductionDB = (1.0f - depthParam) * -24.0f;

            float inputDB = juce::Decibels::gainToDecibels (inhibition + 1e-9f);
            frameMaxInputDB = juce::jmax (frameMaxInputDB, inputDB);

            float reductionDB = softKneeCompressor (inputDB, threshdB, ratio, kneeWidthdB);
            reductionDB = juce::jmax (reductionDB, maxReductionDB);

            frameMinGainDB = juce::jmin (frameMinGainDB, reductionDB);

            float targetGain = juce::Decibels::decibelsToGain (reductionDB);

            // --- Step 4: Smooth the gain ---
            float gainAttackMs  = 5.0f  + (1.0f - speedParam) * 45.0f;
            float gainReleaseMs = 50.0f + (1.0f - speedParam) * 450.0f;
            float gAttackCoeff  = std::exp (-1.0f / (43.0f * gainAttackMs  / 1000.0f));
            float gReleaseCoeff = std::exp (-1.0f / (43.0f * gainReleaseMs / 1000.0f));

            float coeff = (targetGain < smoothedGain[n]) ? gAttackCoeff : gReleaseCoeff;
            smoothedGain[n] = coeff * smoothedGain[n] + (1.0f - coeff) * targetGain;

            outGainPerBand[n] = smoothedGain[n];

            // --- Step 5: Calibrated per-band average for makeup gain ---
            // During calibration: fast convergence (~0.3s per step). After: frozen.
            float avgCoeff = isCalibrating ? 0.95f : 1.0f;
            avgGainHistory[n] = avgCoeff * avgGainHistory[n] + (1.0f - avgCoeff) * smoothedGain[n];
        }

        lastMaxInputDB = frameMaxInputDB;
        lastMinGainDB  = frameMinGainDB;

        updateCalibrationState();
    }

    std::pair<int,int> getBinRange (int bandIndex) const
    {
        return { bandBinStart[bandIndex], bandBinEnd[bandIndex] };
    }

    float getEnvelope (int bandIndex) const { return envelopes[bandIndex]; }
    float getSmoothedGain (int bandIndex) const { return smoothedGain[bandIndex]; }
    float getAverageGain (int bandIndex) const { return avgGainHistory[bandIndex]; }

    void reset()
    {
        envelopes.fill      (0.0f);
        gainReduction.fill  (0.0f);
        smoothedGain.fill   (1.0f);
        avgGainHistory.fill (1.0f);

        isCalibrating = false;
        calibrationFramesRemaining = 0;
    }

    // --- Calibration control ---
    void startCalibration()
    {
        isCalibrating = true;
        calibrationFramesRemaining = 86; // ~2 sec at 43 fps
    }

    void updateCalibrationState()
    {
        if (isCalibrating)
        {
            --calibrationFramesRemaining;
            if (calibrationFramesRemaining <= 0)
                isCalibrating = false;
        }
    }

    bool isCalibrating = false;
    int  calibrationFramesRemaining = 0;

    // Diagnostics — read from UI thread
    float lastMaxInputDB = -100.0f;
    float lastMinGainDB  = 0.0f;

private:
    float softKneeCompressor (float inputDB, float threshDB,
                               float ratio, float kneeWidthDB) const
    {
        float halfKnee = kneeWidthDB / 2.0f;
        float overshoot = inputDB - threshDB;

        if (overshoot < -halfKnee)
            return 0.0f;

        if (overshoot > halfKnee)
            return -(overshoot) * (1.0f - 1.0f / ratio);

        float t = (overshoot + halfKnee) / kneeWidthDB;
        return -(t * t * halfKnee) * (1.0f - 1.0f / ratio);
    }

    float computeBandEnergy (const float* fftMagnitudes, int bandIndex) const
    {
        float sum = 0.0f;
        int start = bandBinStart[bandIndex];
        int end   = bandBinEnd[bandIndex];
        for (int i = start; i <= end; ++i)
            sum += fftMagnitudes[i];
        return (end > start) ? sum / float (end - start + 1) : sum;
    }

    void computeBandBinRanges (int fftSize, double sampleRate)
    {
        int halfSize = fftSize / 2;
        float binHz  = float (sampleRate) / float (fftSize);

        for (int n = 0; n < numBands; ++n)
        {
            float lowHz  = (n == 0)
                ? 0.0f
                : (bandCenters[n] + bandCenters[n-1]) / 2.0f;
            float highHz = (n == numBands - 1)
                ? float (sampleRate / 2.0)
                : (bandCenters[n] + bandCenters[n+1]) / 2.0f;

            bandBinStart[n] = juce::jlimit (0, halfSize - 1, (int)(lowHz  / binHz));
            bandBinEnd[n]   = juce::jlimit (0, halfSize - 1, (int)(highHz / binHz));

            if (bandBinEnd[n] < bandBinStart[n])
                bandBinEnd[n] = bandBinStart[n];
        }
    }

    double currentSampleRate = 44100.0;
    int    currentFftSize    = 2048;

    std::array<float, numBands> envelopes;
    std::array<float, numBands> gainReduction;
    std::array<float, numBands> smoothedGain;
    std::array<float, numBands> avgGainHistory;

    std::array<int, numBands> bandBinStart;
    std::array<int, numBands> bandBinEnd;
};