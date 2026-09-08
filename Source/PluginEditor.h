#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"

//==============================================================================
class CochleaDisplay : public juce::Component, private juce::Timer
{
public:
    CochleaDisplay (CochleaAudioProcessor& p) : processor (p)
    {
        startTimerHz (60);
    }
    ~CochleaDisplay() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        const int   NUM  = ErbBandProcessor::numBands;
        const float W    = (float) getWidth();
        const float H    = (float) getHeight();
        const float gap  = 2.5f;
        const float bw   = (W - (NUM - 1) * gap) / float (NUM);

        const juce::Colour tealDark  = juce::Colour (0xff357c8d).darker  (0.3f);
        const juce::Colour tealLight = juce::Colour (0xff357c8d).brighter (0.2f);
        const juce::Colour orange    = juce::Colour (0xffa33f1c);

        juce::Path baseline;
        for (int i = 0; i < NUM; i++)
        {
            float x = i * (bw + gap) + bw * 0.5f;
            float y = H - processor.bandEnvelopes[i].load() * (H - 8) * 0.28f - 4.0f;
            if (i == 0) baseline.startNewSubPath (x, y);
            else        baseline.lineTo (x, y);
        }
        g.setColour (juce::Colour (0xff1a1a18));
        g.strokePath (baseline, juce::PathStrokeType (1.5f));

        for (int i = 0; i < NUM; i++)
        {
            float x      = i * (bw + gap);
            float envH   = processor.bandEnvelopes[i].load() * (H - 6.0f);
            float gain   = processor.bandGains[i].load();
            float gainDB = juce::Decibels::gainToDecibels (juce::jlimit (0.001f, 1.0f, gain));
            float grNorm = juce::jlimit (0.0f, 1.0f, gainDB / -24.0f);
            float supH   = grNorm * (H - 6.0f) * 0.42f;
            float t      = float (i) / float (NUM - 1);

            if (envH > 1.0f)
            {
                juce::Colour bandColor = tealDark.interpolatedWith (tealLight, t);
                juce::ColourGradient tg (
                    bandColor.withAlpha (0.0f),  x, H,
                    bandColor.withAlpha (0.92f), x, H - envH, false);
                tg.addColour (0.45, bandColor.withAlpha (0.28f));
                g.setGradientFill (tg);
                g.fillRect (x, H - envH, bw, envH);
            }

            if (supH > 1.0f)
            {
                juce::ColourGradient og (
                    orange.withAlpha (0.0f),  x, 0.0f,
                    orange.withAlpha (0.90f), x, supH, false);
                og.addColour (0.45, orange.withAlpha (0.28f));
                g.setGradientFill (og);
                g.fillRect (x, 0.0f, bw, supH);
            }
        }
    }

    void resized() override {}

private:
    void timerCallback() override { repaint(); }
    CochleaAudioProcessor& processor;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaDisplay)
};

//==============================================================================
class CochleaKnob : public juce::Component
{
public:
    CochleaKnob (const juce::Image& knobImg, juce::Colour arcColor, float initialVal = 0.5f)
        : image (knobImg), color (arcColor), value (initialVal)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }

    void paint (juce::Graphics& g) override
    {
        const float w = (float) getWidth();
        const float h = (float) getHeight();

        const float minAngle = juce::MathConstants<float>::pi * 0.75f;
        const float maxAngle = juce::MathConstants<float>::pi * 2.25f;
        const float angle    = minAngle + value * (maxAngle - minAngle)
                               - juce::MathConstants<float>::pi;

        juce::AffineTransform t =
            juce::AffineTransform::rotation (angle, w * 0.5f, h * 0.5f);
        g.drawImageTransformed (image, t, false);

        const float cx    = w * 0.5f;
        const float cy    = h * 0.5f;
        const float r     = w * 0.48f;
        const float start = juce::MathConstants<float>::pi * 0.75f;
        const float end   = start + value * (juce::MathConstants<float>::pi * 1.5f);

        juce::Path arc;
        arc.addArc (cx - r, cy - r, r * 2.0f, r * 2.0f, start, end, true);
        g.setColour (color);
        g.strokePath (arc, juce::PathStrokeType (2.0f,
            juce::PathStrokeType::curved,
            juce::PathStrokeType::rounded));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStartY   = e.getScreenY();
        dragStartVal = value;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        float delta = (dragStartY - e.getScreenY()) / 200.0f;
        value = juce::jlimit (0.0f, 1.0f, dragStartVal + delta);
        repaint();
        if (onValueChange) onValueChange (value);
    }

    float getValue() const { return value; }
    void  setValue (float v) { value = juce::jlimit (0.0f, 1.0f, v); repaint(); }

    std::function<void(float)> onValueChange;

private:
    juce::Image  image;
    juce::Colour color;
    float value        = 0.5f;
    float dragStartY   = 0.0f;
    float dragStartVal = 0.5f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaKnob)
};

//==============================================================================
class CochleaToggle : public juce::Component
{
public:
    CochleaToggle (const juce::Image& offImg, const juce::Image& onImg, bool initialState = true)
        : imageOff (offImg), imageOn (onImg), state (initialState) {}

    void paint (juce::Graphics& g) override
    {
        const juce::Image& img = state ? imageOn : imageOff;
        g.drawImage (img, 0, 0, getWidth(), getHeight(),
                     0, 0, img.getWidth(), img.getHeight());
    }
    void setState (bool s) { state = s; repaint(); }

    void mouseDown (const juce::MouseEvent&) override
    {
        state = !state;
        repaint();
        if (onStateChange) onStateChange (state);
    }

    bool getState() const { return state; }

    std::function<void(bool)> onStateChange;

private:
    juce::Image imageOff, imageOn;
    bool state = true;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaToggle)
};

//==============================================================================
class CochleaDotRow : public juce::Component, private juce::Timer
{
public:
    CochleaDotRow (CochleaAudioProcessor& p,
                   const juce::Image& offImg,
                   const juce::Image& onImg)
        : processor (p), dotOff (offImg), dotOn (onImg)
    {
        startTimerHz (60);
    }
    ~CochleaDotRow() override { stopTimer(); }

    void paint (juce::Graphics& g) override
    {
        const int   NUM  = ErbBandProcessor::numBands;
        const float W    = (float) getWidth();
        const float H    = (float) getHeight();
        const float bw   = W / float (NUM);
        const float dotW = (float) dotOff.getWidth();
        const float dotH = (float) dotOff.getHeight();

        for (int i = 0; i < NUM; i++)
        {
            float gain   = processor.bandGains[i].load();
            float gainDB = juce::Decibels::gainToDecibels (
                               juce::jlimit (0.001f, 1.0f, gain));
            bool active  = gainDB < -1.5f;

            float cx = i * bw + bw * 0.5f;
            float cy = H * 0.5f;

            const juce::Image& img = active ? dotOn : dotOff;
            g.drawImage (img,
                         (int)(cx - dotW * 0.5f),
                         (int)(cy - dotH * 0.5f),
                         (int) dotW, (int) dotH,
                         0, 0,
                         img.getWidth(), img.getHeight());
        }
    }

    void resized() override {}

private:
    void timerCallback() override { repaint(); }
    CochleaAudioProcessor& processor;
    juce::Image dotOff, dotOn;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaDotRow)
};

//==============================================================================
class CochleaAudioProcessorEditor : public juce::AudioProcessorEditor,
                                     private juce::Timer
{
public:
    CochleaAudioProcessorEditor (CochleaAudioProcessor&);
    ~CochleaAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override { repaint(); }

    CochleaAudioProcessor& processor;

    juce::Image backgroundImage;
    juce::Image mainKnobImage;
    juce::Image eqKnobImage;
    juce::Image smKnobImage;
    juce::Image dotOffImage;
    juce::Image dotOnImage;
    juce::Image autoGainOffImage;
    juce::Image autoGainOnImage;

    CochleaDisplay  display;
    std::unique_ptr<CochleaDotRow>   dotRow;
    std::unique_ptr<CochleaToggle>   toggleAutoGain;

    std::unique_ptr<CochleaKnob> knobInhibition;
    std::unique_ptr<CochleaKnob> knobReach;
    std::unique_ptr<CochleaKnob> knobSpeed;
    std::unique_ptr<CochleaKnob> knobDepth;
    std::unique_ptr<CochleaKnob> knobLow;
    std::unique_ptr<CochleaKnob> knobMid;
    std::unique_ptr<CochleaKnob> knobHigh;
    std::unique_ptr<CochleaKnob> knobOutput;
    std::unique_ptr<CochleaKnob> knobBlend;

    juce::TextButton recalibrateButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessorEditor)
};