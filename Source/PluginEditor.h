#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include "PluginProcessor.h"

//==============================================================================
class CochleaKnob : public juce::Component
{
public:
    CochleaKnob (const juce::Image& filmstrip, int numFrames,
                 int frameW, int frameH, float initialVal = 0.5f)
        : strip (filmstrip), frames (numFrames),
          fw (frameW), fh (frameH), value (initialVal)
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }

    void paint (juce::Graphics& g) override
    {
        int frame = juce::jlimit (0, frames - 1, (int)(value * (frames - 1)));
        g.drawImage (strip, 0, 0, getWidth(), getHeight(),
                     0, frame * fh, fw, fh);
    }

    void resized() override {}

    void mouseDown (const juce::MouseEvent& e) override
    {
        dragStartY   = (float) e.getScreenY();
        dragStartVal = value;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        float delta = (dragStartY - (float) e.getScreenY()) / 180.0f;
        value = juce::jlimit (0.0f, 1.0f, dragStartVal + delta);
        repaint();
        if (onValueChange) onValueChange (value);
    }

    float getValue() const { return value; }
    void  setValue (float v) { value = juce::jlimit (0.0f, 1.0f, v); repaint(); }

    std::function<void(float)> onValueChange;

private:
    juce::Image strip;
    int   frames, fw, fh;
    float value        = 0.5f;
    float dragStartY   = 0.0f;
    float dragStartVal = 0.5f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaKnob)
};

//==============================================================================
class CochleaToggle : public juce::Component
{
public:
    CochleaToggle (const juce::Image& filmstrip, int frameW, int frameH,
                   bool initialState = true)
        : strip (filmstrip), fw (frameW), fh (frameH), state (initialState) {}

    void paint (juce::Graphics& g) override
    {
        int frame = state ? 1 : 0;
        g.drawImage (strip, 0, 0, getWidth(), getHeight(),
                     0, frame * fh, fw, fh);
    }

    void resized() override {}

    void mouseDown (const juce::MouseEvent&) override
    {
        state = !state;
        repaint();
        if (onStateChange) onStateChange (state);
    }

    bool getState() const { return state; }
    void setState (bool s) { state = s; repaint(); }

    std::function<void(bool)> onStateChange;

private:
    juce::Image strip;
    int  fw, fh;
    bool state = true;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaToggle)
};

//==============================================================================
class CochleaLED : public juce::Component
{
public:
    CochleaLED (const juce::Image& onImg, const juce::Image& offImg)
        : imgOn (onImg), imgOff (offImg), lit (false) {}

    void paint (juce::Graphics& g) override
    {
        const juce::Image& img = lit ? imgOn : imgOff;
        g.drawImage (img, 0, 0, getWidth(), getHeight(),
                     0, 0, img.getWidth(), img.getHeight());
    }

    void resized() override {}
    void setLit (bool l) { if (l != lit) { lit = l; repaint(); } }

private:
    juce::Image imgOn, imgOff;
    bool lit;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaLED)
};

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
        const float W      = (float) getWidth();
        const float H      = (float) getHeight();
        const float scaleX = W / 700.0f;
        const float scaleY = H / 800.0f;
        const float sc     = juce::jmin (scaleX, scaleY);

        const float OCX = (393.0f - 40.0f) * scaleX;
        const float OCY = (443.0f - 101.0f) * scaleY;
        const float TCX = (484.0f - 40.0f) * scaleX;
        const float TCY = (443.0f - 101.0f) * scaleY;
        const float R   = 271.0f * sc;

        const juce::Colour energyColor = juce::Colour (0xffcf6100);
        const juce::Colour supColor    = juce::Colour (0xff4092a7);

        // Base circles — always visible, very dim
        {
            juce::Path oc, tc;
            oc.addEllipse (OCX - R, OCY - R, R * 2.0f, R * 2.0f);
            tc.addEllipse (TCX - R, TCY - R, R * 2.0f, R * 2.0f);
            g.setColour (energyColor.withAlpha (0.12f));
            g.strokePath (oc, juce::PathStrokeType (0.75f));
            g.setColour (supColor.withAlpha (0.15f));
            g.strokePath (tc, juce::PathStrokeType (0.75f));
        }

        // Orange — clockwise from top
        if (smoothedEnergy > 0.01f)
        {
            const float startAngle = -juce::MathConstants<float>::pi * 0.5f;
            const float endAngle   = startAngle + smoothedEnergy
                                     * juce::MathConstants<float>::pi * 2.0f;
            drawSpeedArc (g, OCX, OCY, R, startAngle, endAngle,
                          smoothedEnergy, energyColor);
        }

        // Teal — counter-clockwise from top
        if (smoothedSup > 0.01f)
        {
            const float startAngle = -juce::MathConstants<float>::pi * 0.5f;
            const float endAngle   = startAngle - smoothedSup
                                     * juce::MathConstants<float>::pi * 2.0f;
            drawSpeedArc (g, TCX, TCY, R, endAngle, startAngle,
                          smoothedSup, supColor);
        }
    }

    void resized() override {}

private:
    void timerCallback() override
    {
        float totalEnv = 0.0f;
        float totalSup = 0.0f;

        for (int i = 0; i < 32; ++i)
        {
            float rawEnv = processor.bandEnvelopes[i].load();
            float envDB  = juce::Decibels::gainToDecibels (
                               juce::jlimit (0.0001f, 1.0f, rawEnv));
            totalEnv += juce::jlimit (0.0f, 1.0f,
                            juce::jmap (envDB, -50.0f, -5.0f, 0.0f, 1.0f));

            float gain   = processor.bandGains[i].load();
            float gainDB = juce::Decibels::gainToDecibels (
                               juce::jlimit (0.001f, 1.0f, gain));
            totalSup += juce::jlimit (0.0f, 1.0f, gainDB / -24.0f);
        }

        float targetEnergy = juce::jlimit (0.0f, 1.0f, totalEnv / 32.0f * 2.5f);
        float targetSup    = juce::jlimit (0.0f, 1.0f, totalSup / 32.0f * 8.0f);

        // Fast attack, slower release — arcs chase signal visibly
        const float att = 0.25f;
        const float rel = 0.06f;
        smoothedEnergy += (targetEnergy > smoothedEnergy ? att : rel)
                          * (targetEnergy - smoothedEnergy);
        smoothedSup    += (targetSup > smoothedSup ? att : rel)
                          * (targetSup - smoothedSup);

        repaint();
    }

    void drawSpeedArc (juce::Graphics& g,
                       float cx, float cy, float r,
                       float startAngle, float endAngle,
                       float intensity, juce::Colour color)
    {
        struct Layer { float width; float alpha; };
        const Layer layers[] = {
            { 24.0f, 0.03f },
            { 14.0f, 0.06f },
            {  7.0f, 0.12f },
            {  3.0f, 0.25f },
            {  1.2f, 0.75f }
        };

        for (auto& layer : layers)
        {
            juce::Path arc;
            arc.addArc (cx - r, cy - r, r * 2.0f, r * 2.0f,
                        startAngle, endAngle, true);
            g.setColour (color.withAlpha (layer.alpha * intensity));
            g.strokePath (arc, juce::PathStrokeType (layer.width,
                juce::PathStrokeType::curved,
                juce::PathStrokeType::rounded));
        }
    }

    CochleaAudioProcessor& processor;
    float smoothedEnergy = 0.0f;
    float smoothedSup    = 0.0f;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaDisplay)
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
    juce::Image knobFilmstrip;
    juce::Image buttonFilmstrip;
    juce::Image ledOnImage;
    juce::Image ledOffImage;

    CochleaDisplay display;

    std::unique_ptr<CochleaKnob>   knobInhibition;
    std::unique_ptr<CochleaKnob>   knobReach;
    std::unique_ptr<CochleaKnob>   knobSpeed;
    std::unique_ptr<CochleaKnob>   knobDepth;
    std::unique_ptr<CochleaKnob>   knobBlend;
    std::unique_ptr<CochleaKnob>   knobOutput;
    std::unique_ptr<CochleaKnob>   knobLow;
    std::unique_ptr<CochleaKnob>   knobMid;
    std::unique_ptr<CochleaKnob>   knobHigh;
    std::unique_ptr<CochleaToggle> toggleAutoGain;
    std::unique_ptr<CochleaLED>    ledClip;

    juce::TextButton calibrateButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CochleaAudioProcessorEditor)
};