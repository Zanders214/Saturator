#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>

#include "Zanders/ZandersTheme.h"

/**
    Saturator's names for the Zanders Plugins Designs tokens (see Zanders/):
    what each signal colour means in Saturator, read from the theme showing now
    (light or dark), plus the font helpers and value formatters.

    Each LED colour has one meaning here and is used for nothing else:
    green is the input level, red the heat (how hard the curve is pushed), blue
    the output level. Amber keeps its house meaning: a key's lamp is on.
*/
namespace Saturator
{
    namespace Palette
    {
        inline const Zanders::Theme& t() { return Zanders::theme(); }

        inline juce::Colour input()  { return t().led.green; }
        inline juce::Colour heat()   { return t().led.red; }
        inline juce::Colour output() { return t().led.blue; }
    }

    /** Legends (Barlow Condensed) and readouts (IBM Plex Mono); see Zanders::Fonts. */
    namespace Fonts
    {
        inline juce::Font sans (float height, bool bold = false, float letterSpacingEm = 0.0f)
        {
            return Zanders::Fonts::legend (height, bold, letterSpacingEm);
        }

        inline juce::Font mono (float height, float letterSpacingEm = 0.0f)
        {
            return Zanders::Fonts::readout (height, letterSpacingEm);
        }
    }

    namespace Format
    {
        /** 0..1 as an integer percentage, e.g. "73%". */
        inline juce::String percent (float x)
        {
            return juce::String (juce::roundToInt (x * 100.0f)) + "%";
        }

        /** Decibels with one decimal and a sign when positive: "+3.5 dB", "0.0 dB", "-12.0 dB". */
        inline juce::String decibels (float db)
        {
            const float shown = std::abs (db) < 0.05f ? 0.0f : db;
            return (shown > 0.0f ? "+" : "") + juce::String (shown, 1) + " dB";
        }

        /** A meter's level: decibels, or "-INF" below -60 dBFS. */
        inline juce::String level (float linear)
        {
            if (linear < 0.001f)
                return "-INF";
            return juce::String (20.0f * std::log10 (linear), 1) + " dB";
        }
    }
}
