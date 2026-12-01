#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

#include "SaturatorTheme.h"
#include "SaturatorVisualModel.h"
#include "Zanders/ZandersDraw.h"

/**
    LevelStrip: Saturator's three signal LEDs (IN / HEAT / OUT), an LED strip in
    the Zanders design system.

    IN and OUT are the input's and output's peak levels (green and blue, lit
    from -48 dBFS up), HEAT how hard the curve is being pushed (red, see
    SaturatorCurves::heat). Each cell has its LED, its name and a live value.

    Read-only: the editor feeds it the meters on its timer.
*/
class LevelStrip : public juce::Component
{
public:
    LevelStrip() { setInterceptsMouseClicks (false, false); }

    void setUiScale (float s) noexcept { uiScale = juce::jmax (0.1f, s); }

    /** Input and output peaks (linear) and the heat (0..1). */
    void setLevels (float inputPeak, float heatAmount, float outputPeak)
    {
        if (juce::exactlyEqual (inputPeak, input) && juce::exactlyEqual (heatAmount, heat) && juce::exactlyEqual (outputPeak, output))
            return;
        input  = inputPeak;
        heat   = heatAmount;
        output = outputPeak;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        using namespace Saturator;
        using M = SaturatorVisualModel;

        struct Cell
        {
            const char*  name;
            juce::Colour colour;
            float        intensity;
            juce::String value;
        };

        const std::array<Cell, 3> cells
        {{
            { "IN",   Palette::input(),  M::levelIntensity (SaturatorCurves::gainToDb (input)),  Format::level (input) },
            { "HEAT", Palette::heat(),   heat,                                                    Format::percent (heat) },
            { "OUT",  Palette::output(), M::levelIntensity (SaturatorCurves::gainToDb (output)), Format::level (output) },
        }};

        const auto& t = Zanders::theme();
        const float s = uiScale;
        const auto  bounds = getLocalBounds().toFloat();

        // An LED strip: engraved lines above and below, and between the cells.
        const auto  n     = (int) cells.size();
        const float line  = Zanders::Draw::hairline (s);
        const float cellW = bounds.getWidth() / (float) n;
        Zanders::Draw::engravedLineH (g, bounds.getX(), bounds.getRight(), bounds.getY(), t, s);
        Zanders::Draw::engravedLineH (g, bounds.getX(), bounds.getRight(), bounds.getBottom() - 2.0f * line, t, s);
        for (int i = 1; i < n; ++i)
            Zanders::Draw::engravedLineV (g, bounds.getX() + cellW * (float) i - line, bounds.getY() + 2.0f * line,
                                          bounds.getBottom() - 2.0f * line, t, s);

        const auto nameFont  = Fonts::sans (12.0f * s, true, 0.08f);   // legend-led
        const auto valueFont = Fonts::mono (9.0f * s);                 // readout-small
        const float pad = 12.0f * s;
        const float led = 10.0f * s;

        for (int i = 0; i < n; ++i)
        {
            const auto& cell = cells[(size_t) i];
            const juce::Rectangle area (bounds.getX() + (float) i * cellW, bounds.getY(), cellW, bounds.getHeight());

            Zanders::Draw::led (g, { area.getX() + pad + led * 0.5f, area.getCentreY() }, led, cell.colour,
                                M::ledLevel (cell.intensity), t, s);

            const float textX = area.getX() + pad + led + 8.0f * s;
            const juce::Rectangle text (textX, area.getCentreY() - 12.0f * s, area.getRight() - textX - 4.0f * s, 24.0f * s);

            g.setFont (nameFont);
            Zanders::Draw::engravedText (g, cell.name, text.withHeight (12.0f * s), juce::Justification::centredLeft,
                                         t.ink.regular, t, s);
            g.setFont (valueFont);
            g.setColour (t.ink.muted);
            g.drawText (cell.value, text.withTrimmedTop (13.0f * s), juce::Justification::centredLeft, false);
        }
    }

private:
    float input  = 0.0f;
    float heat   = 0.0f;
    float output = 0.0f;
    float uiScale = 1.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelStrip)
};
