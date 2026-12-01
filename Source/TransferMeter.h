#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

#include "ParamIDs.h"
#include "SaturatorTheme.h"
#include "SaturatorVisualModel.h"
#include "Zanders/ZandersDraw.h"

/**
    TransferMeter: the curve, as an LED meter (Zanders Plugins Designs).

    Thirty columns of LED segments, one per input level from -36 dBFS (left)
    to 0 dBFS (right), each as tall as that level comes out of the saturation
    (SaturatorVisualModel). A straight diagonal is clean; the more the columns
    flatten towards the right, the harder the curve squashes the peaks, and
    with FOLD they fall back down. The columns are lit up to the input's
    current peak (green, then amber past 60%, red past 85%), so you see where
    on the curve the music sits; the unlit ones stay faintly visible.

    Above it TRANSFER and the character with its drive; below, the input axis.
*/
class TransferMeter : public juce::Component
{
public:
    explicit TransferMeter (const juce::AudioProcessorValueTreeState& state)
        : drive     (state.getRawParameterValue (ParamID::drive)),
          character (state.getRawParameterValue (ParamID::character)),
          bias      (state.getRawParameterValue (ParamID::bias)),
          autoGain  (state.getRawParameterValue (ParamID::autoGain))
    {
        setInterceptsMouseClicks (false, false);
    }

    void setUiScale (float s) noexcept { uiScale = juce::jmax (0.1f, s); }

    /** The input's peak (linear), which lights the columns up to it. */
    void setInputLevel (float peak)
    {
        if (juce::exactlyEqual (peak, inputPeak))
            return;
        inputPeak = peak;
        repaint();
    }

    /** Redraws when a setting the curve depends on has changed. From the editor's timer. */
    void refresh()
    {
        const Settings now = current();
        if (now != shown)
        {
            shown = now;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        using namespace Saturator;
        using M = SaturatorVisualModel;

        const auto& t = Zanders::theme();
        const float s = uiScale;
        const auto settings = current();
        auto b = getLocalBounds().toFloat();

        // --- label row ------------------------------------------------------
        const auto labelRow = b.removeFromTop (14.0f * s);
        g.setFont (Fonts::sans (11.0f * s, true, 0.16f));   // legend-section
        Zanders::Draw::engravedText (g, "TRANSFER", labelRow, juce::Justification::centredLeft, t.ink.regular, t, s);
        g.setFont (Fonts::mono (10.0f * s));                // readout
        const auto readout = juce::String (SaturatorCurves::characterNames[(size_t) settings.character]) + " "
                           + Format::decibels (SaturatorCurves::driveDb (settings.drive));
        Zanders::Draw::engravedText (g, readout, labelRow, juce::Justification::centredRight, t.ink.muted, t, s);

        // --- the meter window -------------------------------------------------
        b.removeFromTop (6.0f * s);
        const auto window = b.removeFromTop (76.0f * s);
        Zanders::Draw::recess (g, window, 4.0f * s, t.cut.meterWindow, t, s, Zanders::Draw::CutStyle::meter);

        const auto  cols    = window.withTrimmedLeft (8.0f * s).withTrimmedRight (8.0f * s)
                                    .withTrimmedTop (7.0f * s).withTrimmedBottom (6.0f * s);
        const int   n       = M::numColumns;
        const float gap     = 2.0f * s;
        const float colW    = (cols.getWidth() - gap * (float) (n - 1)) / (float) n;
        const float segH    = 3.0f * s;
        const float segStep = 5.0f * s;
        const float inputDb = SaturatorCurves::gainToDb (inputPeak);
        const auto  c       = (SaturatorCurves::Character) settings.character;

        for (int i = 0; i < n; ++i)
        {
            const float x      = (float) i / (float) (n - 1);
            const float height = cols.getHeight() * M::columnHeight (c, settings.drive, settings.bias, settings.autoGain, i);
            const float cx     = cols.getX() + (float) i * (colW + gap);
            const bool  lit    = M::columnLit (i, inputDb);

            juce::Colour colour;
            if (x < 0.6f)       colour = lit ? t.meter.low  : t.meter.lowOff;
            else if (x < 0.85f) colour = lit ? t.meter.mid  : t.meter.midOff;
            else                colour = lit ? t.meter.high : t.meter.highOff;

            const int segments = juce::jmax (1, (int) std::floor ((height + segStep - segH) / segStep));
            juce::RectangleList<float> column;
            for (int k = 0; k < segments; ++k)
                column.addWithoutMerging ({ cx, cols.getBottom() - segH - (float) k * segStep, colW, segH });

            if (lit)
            {
                // A 2 px glow in the LED's own colour.
                g.setColour (colour.withAlpha (0.3f));
                g.fillRect (column.getBounds().expanded (1.5f * s));
            }
            g.setColour (colour);
            g.fillRectList (column);
        }

        // --- axis: the input level, dBFS (space-between) ----------------------
        b.removeFromTop (4.0f * s);
        const auto axisRow = b.removeFromTop (12.0f * s);
        g.setFont (Fonts::mono (9.0f * s));   // readout-small
        constexpr std::array<const char*, 5> labels { "-36", "-27", "-18", "-9", "0 dB" };
        const float labelW = 34.0f * s;
        for (size_t k = 0; k < labels.size(); ++k)
        {
            const float anchor = axisRow.getX() + (float) k / 4.0f * axisRow.getWidth();
            auto just = juce::Justification::centred;
            float lx = anchor - labelW * 0.5f;
            if (k == 0)                 { just = juce::Justification::centredLeft;  lx = axisRow.getX(); }
            if (k == labels.size() - 1) { just = juce::Justification::centredRight; lx = axisRow.getRight() - labelW; }
            Zanders::Draw::engravedText (g, labels[k], juce::Rectangle (lx, axisRow.getY(), labelW, axisRow.getHeight()),
                                         just, t.ink.muted, t, s);
        }
    }

private:
    struct Settings
    {
        int   character = -1;
        float drive     = -1.0f;
        float bias      = -1.0f;
        bool  autoGain  = false;

        bool operator!= (const Settings& other) const noexcept
        {
            return character != other.character || ! juce::exactlyEqual (drive, other.drive)
                || ! juce::exactlyEqual (bias, other.bias) || autoGain != other.autoGain;
        }
    };

    Settings current() const noexcept
    {
        return { juce::jlimit (0, SaturatorCurves::numCharacters - 1, juce::roundToInt (character->load())),
                 drive->load(), bias->load(), autoGain->load() >= 0.5f };
    }

    const std::atomic<float>* drive;
    const std::atomic<float>* character;
    const std::atomic<float>* bias;
    const std::atomic<float>* autoGain;
    Settings shown;
    float    inputPeak = 0.0f;
    float    uiScale   = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransferMeter)
};
