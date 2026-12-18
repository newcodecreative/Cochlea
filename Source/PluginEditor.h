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
// CochleaDisplay: circular before/after spectrum with a frequency dial.
//   Frequency runs low (bottom) to high (top), mirrored left and right.
//   Orange = input level per band, teal = output level per band (after Cochlea).
//   A faint neutral line always follows the output path, so the shape never breaks.
//   Teal brightens where Cochlea is turning a band down and leaves fading tracers.
//
// This component covers the whole editor (875 x 1000 logical); only the dial area
// responds to the mouse (hover a band, hold the mouse button to solo it).
// All geometry below is in logical editor pixels (= 2x-asset pixels / 2).
class CochleaDisplay : public juce::Component, private juce::Timer
{
public:
    CochleaDisplay (CochleaAudioProcessor& p) : processor (p)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        inLvl.fill (0.0f);
        outLvl.fill (0.0f);
        sup.fill (0.0f);
        for (auto& h : history) h.fill (kBaseRadius);
        startTimerHz (60);
    }
    ~CochleaDisplay() override
    {
        processor.soloBand.store (-1);
        processor.soloRemaining.store (false);
        stopTimer();
    }

    void paint (juce::Graphics& g) override
    {
        const float cx = kCenterX;
        const float cy = kCenterY;
        const float R  = kRingRadius;

        const juce::Colour energyColor (0xffcf6100);
        const juce::Colour supColor    (0xff4092a7);
        const juce::Colour neutralCol  (0xff8a96a2);
        const juce::Colour dialCol     (0xff9a4a00);   // darker orange for numbers

        drawDial (g, cx, cy, R, dialCol);
        drawHover (g, cx, cy, R, energyColor, supColor);

        const Curve rin  = makeCurve (inLvl);
        const Curve rout = makeCurve (outLvl);

        const auto pin  = makeLoop (rin,  cx, cy, R);
        const auto pout = makeLoop (rout, cx, cy, R);

        // Gap between input and output: the processing itself
        {
            juce::Path gap;
            addLoop (gap, pin);
            addLoop (gap, pout);
            gap.setUsingNonZeroWinding (false);
            g.setColour (supColor.withAlpha (0.16f));
            g.fillPath (gap);
        }

        // Tracers: older output shapes fading away
        for (int k = 0; k < historyCount - 1; ++k)
        {
            const int idx = (historyHead - historyCount + k + kHistory * 2) % kHistory;
            const float age = float (historyCount - 1 - k) / float (kHistory);
            const float a = 0.30f * std::pow (juce::jmax (0.0f, 1.0f - age), 1.6f);
            juce::Path p;
            addLoop (p, makeLoop (history[(size_t) idx], cx, cy, R));
            g.setColour (supColor.withAlpha (a));
            g.strokePath (p, juce::PathStrokeType (1.0f));
        }

        // Resting path: always intact, never disappears
        {
            juce::Path p;
            addLoop (p, pout);
            g.setColour (neutralCol.withAlpha (0.14f));
            g.strokePath (p, juce::PathStrokeType (1.0f));
        }

        // Orange: your signal
        {
            juce::Path p;
            addLoop (p, pin);
            g.setColour (energyColor.withAlpha (0.06f));
            g.strokePath (p, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
            g.setColour (energyColor.withAlpha (0.55f));
            g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        }

        // Teal: the output, brighter where Cochlea is turning a band down
        // Drawn in short continuous runs with smooth joins (no gaps between pieces).
        const int n = (int) pout.size();
        constexpr int runLen = 4;
        for (int start = 0; start < n; start += runLen)
        {
            juce::Path run;
            float alphaSum = 0.0f;
            int   count    = 0;

            for (int k = 0; k <= runLen; ++k)
            {
                const int i = (start + k) % n;
                const auto& pt = pout[(size_t) i];
                if (k == 0) run.startNewSubPath (pt); else run.lineTo (pt);

                if (k < runLen)
                {
                    const float u = (i <= kPts) ? float (i) / float (kPts)
                                                 : float (2 * kPts - i) / float (kPts);
                    const int band = juce::jlimit (0, 31, (int) std::round (u * 31.0f));
                    alphaSum += juce::jlimit (0.0f, 1.0f, 0.22f + sup[(size_t) band] * 3.5f);
                    ++count;
                }
            }

            const float a = alphaSum / (float) juce::jmax (1, count);
            g.setColour (supColor.withAlpha (a * 0.12f));
            g.strokePath (run, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::butt));
            g.setColour (supColor.withAlpha (a));
            g.strokePath (run, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::butt));
        }
    }

    void resized() override {}

    // ---- Mouse: hover a band, hold to solo it, drag to sweep across bands ----
    bool hitTest (int x, int y) override
    {
        const float dx = (float) x - kCenterX;
        const float dy = (float) y - kCenterY;
        return std::sqrt (dx * dx + dy * dy) <= kRingRadius * 1.08f;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        if (! latched) setHover (bandAt (e.position));
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (! soloing && ! latched) setHover (-1);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        // Only a real right-click opens the size menu from here. Ctrl+click is not
        // forwarded: inside the dial, Ctrl belongs to the solo (it latches the hold).
        if (e.mods.isPopupMenu() && e.mods.isRightButtonDown())
        {
            if (auto* parent = getParentComponent())
                parent->mouseDown (e.getEventRelativeTo (parent));
            return;
        }

        latched = false;   // clicking the ring while a solo is held starts a fresh solo

        const int b = bandAt (e.position);
        setHover (b);
        if (b >= 0)
        {
            soloing = true;
            soloRemainingMode = e.mods.isShiftDown();
            processor.soloRemaining.store (soloRemainingMode);
            processor.soloBand.store (b);
            repaint();
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const int b = bandAt (e.position);
        if (b < 0) return;
        setHover (b);
        if (soloing)
        {
            soloRemainingMode = e.mods.isShiftDown();
            processor.soloRemaining.store (soloRemainingMode);
            processor.soloBand.store (b);
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        soloing = false;

        if (latched)    // Ctrl was pressed during the hold: keep the solo going
        {
            repaint();
            return;
        }

        soloRemainingMode = false;
        processor.soloBand.store (-1);
        processor.soloRemaining.store (false);
        setHover (hitTest ((int) e.position.x, (int) e.position.y) ? bandAt (e.position) : -1);
        repaint();
    }

private:
    int bandAt (juce::Point<float> p) const
    {
        const float dx = p.x - kCenterX;
        const float dy = p.y - kCenterY;
        if (std::sqrt (dx * dx + dy * dy) > kRingRadius * 1.08f) return -1;
        const float phi = std::atan2 (std::abs (dx), dy);          // 0 = bottom, pi = top
        const float u   = juce::jlimit (0.0f, 1.0f, phi / juce::MathConstants<float>::pi);
        return juce::jlimit (0, 31, (int) std::round (u * 31.0f));
    }

    void setHover (int b)
    {
        if (b != hoverBand) { hoverBand = b; repaint(); }
    }

    // Highlight the hovered band (both mirrored sides) and show its frequency
    void drawHover (juce::Graphics& g, float cx, float cy, float R,
                    juce::Colour orange, juce::Colour teal) const
    {
        const int b = hoverBand;
        if (b < 0) return;

        const float pi   = juce::MathConstants<float>::pi;
        const float phi1 = juce::jmax (0.0f, (float (b) - 0.5f) / 31.0f * pi);
        const float phi2 = juce::jmin (pi,   (float (b) + 0.5f) / 31.0f * pi);

        juce::Path wedge;
        wedge.addPieSegment (cx - R, cy - R, R * 2.0f, R * 2.0f, pi - phi2, pi - phi1, 0.35f);
        wedge.addPieSegment (cx - R, cy - R, R * 2.0f, R * 2.0f, phi1 - pi, phi2 - pi, 0.35f);

        // Orange = your original signal, teal = what Cochlea outputs
        const juce::Colour neutral (0xff8a96a2);
        const bool active = soloing || latched;
        const juce::Colour col = ! active ? orange : (soloRemainingMode ? neutral : teal);
        g.setColour (col.withAlpha (active ? 0.22f : 0.08f));
        g.fillPath (wedge);

        const float hz = ErbBandProcessor::bandCenters[(size_t) b];
        const juce::String freq = hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz"
                                                : juce::String ((int) std::round (hz)) + " Hz";

        g.setFont (juce::Font ("Monaco", 16.0f, juce::Font::plain));
        g.setColour (col.withAlpha (0.75f));
        g.drawText (freq, juce::Rectangle<float> (cx - 80.0f, cy - 18.0f, 160.0f, 20.0f),
                    juce::Justification::centred, false);

        g.setFont (juce::Font ("Monaco", 11.0f, juce::Font::plain));
        g.setColour (col.withAlpha (active ? 0.9f : 0.45f));
        const char* modeText = ! active ? "HOLD: WHAT'S REMOVED"
                             : latched ? (soloRemainingMode ? "HELD: REMAINS" : "HELD: REMOVED")
                                       : (soloRemainingMode ? "SOLO: REMAINS" : "SOLO: REMOVED");
        g.drawText (modeText,
                    juce::Rectangle<float> (cx - 100.0f, cy + 2.0f, 200.0f, 16.0f),
                    juce::Justification::centred, false);

        g.setColour (col.withAlpha (0.35f));
        g.drawText (active ? "SHIFT TO SWITCH" : "SHIFT: WHAT REMAINS",
                    juce::Rectangle<float> (cx - 100.0f, cy + 18.0f, 200.0f, 16.0f),
                    juce::Justification::centred, false);

        // Latch hint: appears while the mouse is held, and stays while a solo is held
        if (active)
        {
            g.setColour (col.withAlpha (latched ? 0.85f : 0.55f));
            g.drawText (latched ? "CTRL TO RELEASE" : "CTRL TO HOLD",
                        juce::Rectangle<float> (cx - 100.0f, cy + 34.0f, 200.0f, 16.0f),
                        juce::Justification::centred, false);
        }
    }

    // ---- Geometry (logical editor pixels) ----
    // Circle center = (878.5, 900) in the 1750 x 2000 asset, halved. X is nudged to line
    // up with the centre line of the background grid.
    static constexpr float kCenterX    = 439.25f;
    static constexpr float kCenterY    = 450.0f;
    static constexpr float kRingRadius = 320.0f;    // dial ring; numbers sit on it
    static constexpr float kBaseRadius = 0.40f;     // curve radius (x ring) at level 0
    static constexpr float kRadiusSpan = 0.52f;     // added radius (x ring) at level 1

    // ---- Level scaling ----
    // Envelopes are linear FFT magnitudes, so levels are shown in dB, and the dial
    // shows spectral SHAPE: the average level across bands sits on a steady ring
    // (kRestLevel) and each band bulges out or dips in from it. This keeps the
    // shape centered instead of piling up wherever the music is loudest.
    // The tilt lifts highs / lowers lows (dB per octave, 0 = off) so that normal
    // music, which is bass-heavy, comes out roughly round.
    static constexpr float kRangeDB       = 36.0f;  // dB spanned by level 0..1
    static constexpr float kRestLevel     = 0.55f;  // where the average sits (0..1)
    static constexpr float kTiltDBPerOct  = 3.0f;
    static constexpr float kMeanSmoothing = 0.08f;

    static constexpr int kPts     = 128;            // points per half of the loop
    static constexpr int kHistory = 26;             // tracer length in frames

    using Curve = std::array<float, kPts + 1>;

    // Smooth curve through the band values (Catmull-Rom). The ends are mirrored so the
    // slope is zero at the top and bottom, where the left and right halves meet.
    static float interpBands (const std::array<float, 32>& a, float u)
    {
        const float x = u * 31.0f;
        const int   i = juce::jlimit (0, 30, (int) std::floor (x));
        const float t = x - (float) i;

        const float p1 = a[(size_t) i];
        const float p2 = a[(size_t) i + 1];
        const float p0 = (i > 0)  ? a[(size_t) i - 1] : a[1];
        const float p3 = (i < 30) ? a[(size_t) i + 2] : a[30];

        const float v = 0.5f * ((2.0f * p1)
                              + (-p0 + p2) * t
                              + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t * t
                              + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t * t * t);
        return juce::jlimit (0.0f, 1.0f, v);
    }

    static Curve makeCurve (const std::array<float, 32>& raw)
    {
        // Light 1-2-1 smoothing across neighbouring bands (display only)
        std::array<float, 32> lvl;
        for (size_t i = 0; i < 32; ++i)
        {
            const float lo = raw[i > 0  ? i - 1 : 1];
            const float hi = raw[i < 31 ? i + 1 : 30];
            lvl[i] = 0.25f * lo + 0.5f * raw[i] + 0.25f * hi;
        }

        Curve c;
        for (int i = 0; i <= kPts; ++i)
            c[(size_t) i] = kBaseRadius + kRadiusSpan * interpBands (lvl, float (i) / float (kPts));
        return c;
    }

    // Closed loop: right side bottom -> top, then left side top -> bottom.
    static std::vector<juce::Point<float>> makeLoop (const Curve& c, float cx, float cy, float R)
    {
        std::vector<juce::Point<float>> pts;
        pts.reserve ((size_t) kPts * 2);
        auto pt = [&] (int i, float side)
        {
            const float phi = float (i) / float (kPts) * juce::MathConstants<float>::pi;
            const float r   = c[(size_t) i] * R;
            return juce::Point<float> (cx + side * r * std::sin (phi), cy + r * std::cos (phi));
        };
        for (int i = 0; i <= kPts; ++i)     pts.push_back (pt (i, 1.0f));
        for (int i = kPts - 1; i >= 1; --i) pts.push_back (pt (i, -1.0f));
        return pts;
    }

    static void addLoop (juce::Path& p, const std::vector<juce::Point<float>>& pts)
    {
        p.startNewSubPath (pts.front());
        for (size_t i = 1; i < pts.size(); ++i)
            p.lineTo (pts[i]);
        p.closeSubPath();
    }

    // Position (0 = 20 Hz, 1 = 20 kHz) of a frequency around the dial.
    static float freqToU (float hz)
    {
        const auto& bc = ErbBandProcessor::bandCenters;
        if (hz <= bc.front()) return 0.0f;
        if (hz >= bc.back())  return 1.0f;
        for (size_t i = 0; i + 1 < bc.size(); ++i)
        {
            if (hz >= bc[i] && hz <= bc[i + 1])
            {
                const float t = (std::log (hz) - std::log (bc[i]))
                              / (std::log (bc[i + 1]) - std::log (bc[i]));
                return (float (i) + t) / 31.0f;
            }
        }
        return 1.0f;
    }

    // Frequency numbers inside the ring, with a small tick at each one.
    void drawDial (juce::Graphics& g, float cx, float cy, float R, juce::Colour col) const
    {
        struct Mark { float hz; const char* text; };
        static const Mark marks[] = {
            {    20.0f, "20"  }, {   100.0f, "100" }, {   200.0f, "200" },
            {   500.0f, "500" }, {  1000.0f, "1k"  }, {  2000.0f, "2k"  },
            {  5000.0f, "5k"  }, { 10000.0f, "10k" }, { 20000.0f, "20k" }
        };

        g.setFont (juce::Font ("Monaco", 13.0f, juce::Font::plain));

        for (const auto& m : marks)
        {
            const float phi   = freqToU (m.hz) * juce::MathConstants<float>::pi;
            const float s     = std::sin (phi);
            const float c     = std::cos (phi);
            const bool  onAxis = (m.hz <= 20.0f || m.hz >= 20000.0f);

            for (int side = (onAxis ? 0 : -1); side <= 1; side += 2)
            {
                const float sx = onAxis ? 0.0f : (float) side * s;

                g.setColour (col.withAlpha (0.28f));
                g.drawLine (cx + sx * R * 0.945f, cy + c * R * 0.945f,
                            cx + sx * R * 0.968f, cy + c * R * 0.968f, 1.0f);

                const float tx = cx + sx * R * 0.99f;
                const float ty = cy + c  * R * 0.99f;
                g.setColour (col.withAlpha (0.42f));
                g.drawText (m.text,
                            juce::Rectangle<float> (tx - 24.0f, ty - 8.0f, 48.0f, 16.0f),
                            juce::Justification::centred, false);

                if (onAxis) break;
            }
        }
    }

    void timerCallback() override
    {
        // Keyboard modifiers are read straight from the system, so this works even
        // when the mouse is not moving and the plugin window has no key focus.
        const auto mods = juce::ModifierKeys::getCurrentModifiersRealtime();

        // Ctrl pressed during a hold latches the solo (mouse is then free for the knobs).
        // Ctrl pressed again releases it.
        const bool ctrl = mods.isCtrlDown();
        if (ctrl && ! prevCtrl)
        {
            if (soloing && ! latched)
            {
                latched = true;
                repaint();
            }
            else if (latched)
            {
                latched           = false;
                soloing           = false;
                soloRemainingMode = false;
                processor.soloBand.store (-1);
                processor.soloRemaining.store (false);
                hoverBand = -1;
                repaint();
            }
        }
        prevCtrl = ctrl;

        // Shift while a solo is active switches removed / remains
        if (soloing || latched)
        {
            const bool shift = mods.isShiftDown();
            if (shift != soloRemainingMode)
            {
                soloRemainingMode = shift;
                processor.soloRemaining.store (shift);
            }
        }

        std::array<float, 32> inDB, gainDB;
        float meanDB = 0.0f;

        for (int i = 0; i < 32; ++i)
        {
            const float tilt = kTiltDBPerOct
                             * std::log2 (ErbBandProcessor::bandCenters[(size_t) i] / 1000.0f);
            inDB[(size_t) i]   = juce::Decibels::gainToDecibels (
                                     juce::jmax (0.0001f, processor.bandEnvelopes[(size_t) i].load())) + tilt;
            gainDB[(size_t) i] = juce::Decibels::gainToDecibels (
                                     juce::jlimit (0.001f, 1.0f, processor.bandGains[(size_t) i].load()));
            meanDB += inDB[(size_t) i];
        }
        meanDB /= 32.0f;

        if (! meanPrimed) { refDB = meanDB; meanPrimed = true; }
        refDB += kMeanSmoothing * (meanDB - refDB);

        auto toLevel = [this] (float db)
        {
            return juce::jlimit (0.0f, 1.0f, kRestLevel + (db - refDB) / kRangeDB);
        };

        for (int i = 0; i < 32; ++i)
        {
            const float inT  = toLevel (inDB[(size_t) i]);
            const float outT = toLevel (inDB[(size_t) i] + gainDB[(size_t) i]);
            const float supT = juce::jlimit (0.0f, 1.0f, gainDB[(size_t) i] / -24.0f);

            auto& in  = inLvl[(size_t) i];
            auto& out = outLvl[(size_t) i];
            auto& sp  = sup[(size_t) i];

            in  += (inT  > in  ? 0.5f  : 0.12f) * (inT  - in);
            out += (outT > out ? 0.4f  : 0.10f) * (outT - out);
            sp  += (supT > sp  ? 0.35f : 0.08f) * (supT - sp);
        }

        history[(size_t) historyHead] = makeCurve (outLvl);
        historyHead  = (historyHead + 1) % kHistory;
        historyCount = juce::jmin (historyCount + 1, kHistory);

        repaint();
    }

    CochleaAudioProcessor& processor;

    std::array<float, 32> inLvl, outLvl, sup;
    std::array<Curve, kHistory> history;
    int   historyHead  = 0;
    int   historyCount = 0;
    float refDB        = 0.0f;
    int   hoverBand    = -1;
    bool  soloing      = false;
    bool  soloRemainingMode = false;
    bool  latched      = false;   // solo kept on after the mouse button is released
    bool  prevCtrl     = false;
    bool  meanPrimed   = false;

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
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback() override { repaint(); }
    void showScaleMenu();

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