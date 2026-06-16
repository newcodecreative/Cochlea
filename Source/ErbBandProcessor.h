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
 */

class ErbBandProcessor
{
public:
    static constexpr int numBands = 32;

    // ERB band center frequencies (Hz)
    // Source: Glasberg & Moore (1990) ERB-rate formula
    // Scientifically grounded — computed directly from the published formula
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

        // Pre-compute FFT bin index ranges for each ERB band
        computeBandBinRanges (fftSize, sampleRate);

        // Zero all state
        envelopes.fill    (0.0f);
        gainReduction.fill(0.0f);
        smoothedGain.fill (1.0f);
    }

    /**
     * Process one FFT magnitude frame.
     *
     * @param fftMagnitudes  Pointer to fftSize/2 magnitude values from the FFT
     * @param inhibition     0.0-1.0, scales the lateral inhibition strength (Inhibition knob)
     * @param reach          0.0-1.0, scales how many neighbors participate (Reach knob)
     * @param speed          0.0-1.0, controls envelope and gain smoothing speed (Speed knob)
     * @param depth          0.0-1.0, scales maximum gain reduction (Depth knob)
     * @param outGainPerBand Output array — gain multiplier per band to apply to FFT data
     */
    void process (const float* fftMagnitudes,
                  float inhibitionParam,
                  float reachParam,
                  float speedParam,
                  float depthParam,
                  float* outGainPerBand)
    {
        // --- Step 1: Measure per-band envelope ---
        // Time constant for envelope follower — Speed knob maps 10ms (fast) to 200ms (slow)
        float attackMs   = 2.0f;
float releaseMs  = 20.0f + (1.0f - speedParam) * 80.0f;
float attackCoeff  = std::exp (-1.0f / (43.0f * attackMs  / 1000.0f));
float releaseCoeff = std::exp (-1.0f / (43.0f * releaseMs / 1000.0f));
        // Note: 43.0f approximates FFT frames per second at 2048 window / 44100Hz / 50% overlap

        for (int n = 0; n < numBands; ++n)
        {
            float bandEnergy = computeBandEnergy (fftMagnitudes, n);
            // Leaky integrator — smooth the envelope
            float coeff = (bandEnergy > envelopes[n]) ? attackCoeff : releaseCoeff;
envelopes[n] = coeff * envelopes[n] + (1.0f - coeff) * bandEnergy;
        }

        // --- Step 2: Lateral inhibition network ---
        // Weights: informed approximation from Moore & Glasberg (1983) excitation patterns
        // Asymmetric: upward spread of masking is stronger (low side suppresses high more)
        const float w0       = 1.0f;   // own band — scientifically grounded
        const float wAbove1  = 0.30f;  // one band higher in frequency — informed approximation
        const float wAbove2  = 0.09f;  // two bands higher
        const float wAbove3  = 0.03f;  // three bands higher
        const float wBelow1  = 0.05f;  // one band lower — informed approximation (steeper falloff)
        const float wBelow2  = 0.002f; // two bands lower — effectively negligible

        // Reach knob scales how many neighbor tiers participate
        // reach < 0.33: only immediate neighbors (±1)
        // reach < 0.66: up to ±2
        // reach >= 0.66: full ±3 on high side, ±2 on low side
        int reachTiers = (reachParam < 0.33f) ? 1 : (reachParam < 0.66f) ? 2 : 3;

        for (int n = 0; n < numBands; ++n)
        {
            float weightSum  = w0;
            float inhibition = w0 * envelopes[n];

            // High-frequency neighbors (upward spread — less suppression per step)
            if (reachTiers >= 1 && n + 1 < numBands)
                { inhibition += wAbove1 * envelopes[n+1]; weightSum += wAbove1; }
            if (reachTiers >= 2 && n + 2 < numBands)
                { inhibition += wAbove2 * envelopes[n+2]; weightSum += wAbove2; }
            if (reachTiers >= 3 && n + 3 < numBands)
                { inhibition += wAbove3 * envelopes[n+3]; weightSum += wAbove3; }

            // Low-frequency neighbors (downward spread — stronger suppression per step)
            if (reachTiers >= 1 && n - 1 >= 0)
                { inhibition += wBelow1 * envelopes[n-1]; weightSum += wBelow1; }
            if (reachTiers >= 2 && n - 2 >= 0)
                { inhibition += wBelow2 * envelopes[n-2]; weightSum += wBelow2; }

            // Normalize — makes behavior consistent across edge and center bands
            inhibition /= weightSum;

            // Scale by Inhibition knob — at 0.0, inhibition equals own envelope only
            float ownOnly = envelopes[n];
            inhibition = ownOnly + inhibitionParam * (inhibition - ownOnly);

            // --- Step 3: Gain curve ---
            // Soft-knee compressor transfer function
            // Threshold and ratio chosen to produce subtle effect at default knob positions
            float threshdB  = -18.0f;
            float ratio      = 3.0f;
            float kneeWidthdB = 8.0f;
            float maxReductionDB = depthParam * -24.0f; // Depth knob: 0 = no limit, 1 = max -24dB

            float inputDB = juce::Decibels::gainToDecibels (inhibition + 1e-9f);
            float reductionDB = softKneeCompressor (inputDB, threshdB, ratio, kneeWidthdB);
            reductionDB = std::max (reductionDB, maxReductionDB); // apply depth floor

            float targetGain = juce::Decibels::decibelsToGain (reductionDB);

            // --- Step 4: Smooth the gain ---
            float gainAttackMs  = 5.0f  + (1.0f - speedParam) * 45.0f;
            float gainReleaseMs = 50.0f + (1.0f - speedParam) * 450.0f;
            float attackCoeff   = std::exp (-1.0f / (currentSampleRate * gainAttackMs  / 1000.0f * 43.0f));
            float releaseCoeff  = std::exp (-1.0f / (currentSampleRate * gainReleaseMs / 1000.0f * 43.0f));

            float coeff = (targetGain < smoothedGain[n]) ? attackCoeff : releaseCoeff;
            smoothedGain[n] = coeff * smoothedGain[n] + (1.0f - coeff) * targetGain;

            outGainPerBand[n] = smoothedGain[n];
        }
    }

    /**
     * Returns the FFT bin index range for a given ERB band.
     * Used by the display to map band activity to visual positions.
     */
    std::pair<int,int> getBinRange (int bandIndex) const
    {
        return { bandBinStart[bandIndex], bandBinEnd[bandIndex] };
    }

    /**
     * Returns the current smoothed envelope for a band (for display use).
     */
    float getEnvelope (int bandIndex) const { return envelopes[bandIndex]; }

    /**
     * Returns the current smoothed gain for a band (for display use).
     */
    float getSmoothedGain (int bandIndex) const { return smoothedGain[bandIndex]; }

    void reset()
    {
        envelopes.fill    (0.0f);
        gainReduction.fill(0.0f);
        smoothedGain.fill (1.0f);
    }

private:
    // --- Soft-knee compressor transfer function ---
    // Returns gain reduction in dB (negative value)
    float softKneeCompressor (float inputDB, float threshDB,
                               float ratio, float kneeWidthDB) const
    {
        float halfKnee = kneeWidthDB / 2.0f;
        float overshoot = inputDB - threshDB;

        if (overshoot < -halfKnee)
            return 0.0f; // below knee — no reduction

        if (overshoot > halfKnee)
            return (overshoot) * (1.0f - 1.0f / ratio); // above knee — full ratio

        // Within the knee — smooth transition
        float t = (overshoot + halfKnee) / kneeWidthDB;
        return t * t * (halfKnee) * (1.0f - 1.0f / ratio);
    }

    // --- Compute energy in a single ERB band from FFT magnitudes ---
    float computeBandEnergy (const float* fftMagnitudes, int bandIndex) const
    {
        float sum = 0.0f;
        int start = bandBinStart[bandIndex];
        int end   = bandBinEnd[bandIndex];
        for (int i = start; i <= end; ++i)
            sum += fftMagnitudes[i];
            float avg = (end > start) ? sum / float (end - start + 1) : sum;
            return avg;
    }

    // --- Pre-compute which FFT bins belong to each ERB band ---
    void computeBandBinRanges (int fftSize, double sampleRate)
    {
        int halfSize = fftSize / 2;
        float binHz  = float (sampleRate) / float (fftSize);

        for (int n = 0; n < numBands; ++n)
        {
            // Band edges: midpoint between adjacent center frequencies
            float lowHz  = (n == 0)
                ? 0.0f
                : (bandCenters[n] + bandCenters[n-1]) / 2.0f;
            float highHz = (n == numBands - 1)
                ? float (sampleRate / 2.0)
                : (bandCenters[n] + bandCenters[n+1]) / 2.0f;

            bandBinStart[n] = juce::jlimit (0, halfSize - 1, (int)(lowHz  / binHz));
            bandBinEnd[n]   = juce::jlimit (0, halfSize - 1, (int)(highHz / binHz));

            // Guarantee at least one bin per band
            if (bandBinEnd[n] < bandBinStart[n])
                bandBinEnd[n] = bandBinStart[n];
        }
    }

    double currentSampleRate = 44100.0;
    int    currentFftSize    = 2048;

    std::array<float, numBands> envelopes;
    std::array<float, numBands> gainReduction;
    std::array<float, numBands> smoothedGain;

    std::array<int, numBands> bandBinStart;
    std::array<int, numBands> bandBinEnd;
};