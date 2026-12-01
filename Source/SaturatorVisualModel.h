#pragma once

#include <algorithm>
#include <cmath>

#include "SaturatorCurves.h"

/**
    SaturatorVisualModel: the numbers behind the editor's meters, framework-free.

    The TRANSFER meter is the curve itself, drawn from SaturatorCurves so the
    picture can't drift from the sound: 30 columns, each an input level from
    -36 dBFS (left) to 0 dBFS (right), as tall as that level comes out of DRIVE,
    BIAS, the curve and AUTO GAIN (on the same -36..0 dB scale). The columns
    light up to the input's current peak.

    The LED strip's three lamps follow the design system's rule:
    brightness = 0.2 + 1.6 x intensity (capped at 1), off at zero.
*/
struct SaturatorVisualModel
{
    using Character = SaturatorCurves::Character;

    static constexpr int   numColumns = 30;
    static constexpr float floorDb    = -36.0f;   // the meter's quietest column and lowest level
    static constexpr float ledFloorDb = -48.0f;   // the level LEDs are dark below this

    /** The input level column `index` stands for, -36..0 dBFS. */
    static float columnInputDb (int index) noexcept
    {
        const int i = std::clamp (index, 0, numColumns - 1);
        return floorDb + (0.0f - floorDb) * (float) i / (float) (numColumns - 1);
    }

    /** The level (dBFS) a sine peaking at `inputDb` comes out at. */
    static float outputDb (Character c, float drive, float bias, bool autoGain, float inputDb) noexcept
    {
        const float gain   = SaturatorCurves::driveGain (drive);
        const float shift  = SaturatorCurves::biasOffset (bias);
        const float makeup = autoGain ? SaturatorCurves::autoGain (c, gain, shift) : 1.0f;
        const float x      = SaturatorCurves::dbToGain (inputDb);
        const float out    = std::max (std::abs (SaturatorCurves::saturate (c, gain * x, shift)),
                                       std::abs (SaturatorCurves::saturate (c, -gain * x, shift)));
        return SaturatorCurves::gainToDb (makeup * out);
    }

    /** A column's height, 0.06..1 of the window: the output level on the meter's
        -36..0 dB scale, over a 6% floor so every column shows. */
    static float columnHeight (Character c, float drive, float bias, bool autoGain, int index) noexcept
    {
        const float db = outputDb (c, drive, bias, autoGain, columnInputDb (index));
        const float position = std::clamp ((db - floorDb) / (0.0f - floorDb), 0.0f, 1.0f);
        return 0.06f + 0.94f * position;
    }

    /** Whether column `index` is lit by an input peaking at `inputDb`. */
    static bool columnLit (int index, float inputDb) noexcept
    {
        return inputDb > floorDb - 0.5f && columnInputDb (index) <= inputDb + 1.0e-4f;
    }

    /** A level LED's intensity, 0 at -48 dBFS and below to 1 at 0 dBFS. */
    static float levelIntensity (float db) noexcept
    {
        return std::clamp ((db - ledFloorDb) / (0.0f - ledFloorDb), 0.0f, 1.0f);
    }

    /** An LED's brightness for an intensity: off at zero, else 0.2 + 1.6 x, capped at 1. */
    static float ledLevel (float intensity) noexcept
    {
        return intensity <= 0.0f ? 0.0f : std::min (1.0f, 0.2f + 1.6f * intensity);
    }

    /** A meter's level after a frame of `seconds`: it jumps up to a louder
        `peak` and falls at 20 dB a second (both linear amplitudes). */
    static float fall (float shown, float peak, float seconds) noexcept
    {
        const float fallen = shown * SaturatorCurves::dbToGain (-20.0f * std::max (0.0f, seconds));
        return std::max (peak, fallen < 1.0e-5f ? 0.0f : fallen);
    }
};
