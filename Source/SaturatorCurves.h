#pragma once

#include <algorithm>
#include <array>
#include <cmath>

/**
    SaturatorCurves: the saturation itself, as pure functions.

    Framework-free (no JUCE), so the engine runs them on the audio thread, the
    editor draws the very same curves, and the tests check them directly. Every
    shaper passes through zero with a slope of one, so a quiet signal comes out
    at the level it went in and DRIVE alone decides how hard it is pushed.

      - TAPE: a soft, symmetric tanh. Odd harmonics, rounding off gently.
      - TUBE: asymmetric. The positive half softens like tape, the negative
        half flattens earlier and lower, which adds even harmonics.
      - CLIP: straight up to the knee, then a short rounded knee into a hard
        ceiling at 1. Bright, dense odd harmonics.
      - FOLD: a sine wavefolder. Past full scale the wave folds back on
        itself, so pushing harder makes new harmonics rather than a ceiling.

    BIAS shifts the signal before the curve (and takes the shift back out after
    it), so the two halves of the wave meet different parts of the curve: more
    even harmonics, like a tape machine or a tube biased off-centre.
*/
namespace SaturatorCurves
{
    enum class Character { tape = 0, tube, clip, fold };
    inline constexpr int numCharacters = 4;
    inline constexpr std::array<const char*, numCharacters> characterNames { "TAPE", "TUBE", "CLIP", "FOLD" };

    /** DRIVE 0..1 spans 0 to +36 dB of gain into the curve. */
    inline constexpr float maxDriveDb = 36.0f;
    /** BIAS 0..1 shifts the signal by up to half of full scale. */
    inline constexpr float maxBias = 0.5f;
    /** TONE -1..1 tilts the treble down or up by up to 6 dB, either side of 800 Hz. */
    inline constexpr float maxToneDb = 6.0f;
    inline constexpr float tonePivotHz = 800.0f;

    inline Character characterFromIndex (int index) noexcept
    {
        return (Character) std::clamp (index, 0, numCharacters - 1);
    }

    inline float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }

    inline float gainToDb (float gain, float floorDb = -120.0f) noexcept
    {
        return gain > 0.0f ? std::max (floorDb, 20.0f * std::log10 (gain)) : floorDb;
    }

    inline float driveDb (float drive) noexcept    { return maxDriveDb * std::clamp (drive, 0.0f, 1.0f); }
    inline float driveGain (float drive) noexcept  { return dbToGain (driveDb (drive)); }
    inline float biasOffset (float bias) noexcept  { return maxBias * std::clamp (bias, 0.0f, 1.0f); }
    inline float toneDb (float tone) noexcept      { return maxToneDb * std::clamp (tone, -1.0f, 1.0f); }

    // --- The shapers ---------------------------------------------------------------

    inline float tape (float u) noexcept { return std::tanh (u); }

    /** Positive half: 1 - e^-u (ceiling +1). Negative half: (e^(1.5u) - 1) / 1.5
        (floor -2/3). Both leave zero with a slope of one. */
    inline float tube (float u) noexcept
    {
        constexpr float k = 1.5f;
        return u >= 0.0f ? 1.0f - std::exp (-u) : (std::exp (k * u) - 1.0f) / k;
    }

    /** Linear to 0.8, a quadratic knee to 1.2, then a hard ceiling at 1. */
    inline float clip (float u) noexcept
    {
        constexpr float kneeStart = 0.8f;
        constexpr float kneeEnd   = 1.2f;
        const float a = std::abs (u);
        float y = 1.0f;
        if (a <= kneeStart)
            y = a;
        else if (a < kneeEnd)
            y = a - (a - kneeStart) * (a - kneeStart) / (2.0f * (kneeEnd - kneeStart));
        return std::copysign (y, u);
    }

    inline float fold (float u) noexcept { return std::sin (u); }

    inline float shape (Character c, float u) noexcept
    {
        switch (c)
        {
            case Character::tube: return tube (u);
            case Character::clip: return clip (u);
            case Character::fold: return fold (u);
            case Character::tape: break;
        }
        return tape (u);
    }

    /** The curve with BIAS: shift, shape, and take the shift's own level back out,
        so silence stays silent. `u` is the signal after DRIVE's gain. */
    inline float saturate (Character c, float u, float offset) noexcept
    {
        return shape (c, u + offset) - shape (c, offset);
    }

    /** How hard the loudest part of the signal is pushed into the curve, 0..1:
        how much the curve has taken off the driven peak (0 while it's still on
        the straight part, towards 1 deep into it). */
    inline float heat (Character c, float drivenPeak, float offset = 0.0f) noexcept
    {
        if (drivenPeak <= 1.0e-6f)
            return 0.0f;
        const float out = std::max (std::abs (saturate (c, drivenPeak, offset)),
                                    std::abs (saturate (c, -drivenPeak, offset)));
        return std::clamp (1.0f - out / drivenPeak, 0.0f, 1.0f);
    }

    /** The level AUTO GAIN puts back: a -12 dBFS sine comes out of DRIVE, BIAS and
        the curve as loud (RMS) as it went in, whatever the settings. The DC that
        BIAS and TUBE leave is not counted, as the engine filters it out. */
    inline float autoGain (Character c, float gain, float offset) noexcept
    {
        constexpr int   points    = 64;
        constexpr float amplitude = 0.25f;
        constexpr float twoPi     = 6.28318530718f;

        std::array<float, points> out {};
        float mean = 0.0f;
        for (int i = 0; i < points; ++i)
        {
            const float x = amplitude * std::sin (twoPi * ((float) i + 0.5f) / (float) points);
            out[(size_t) i] = saturate (c, gain * x, offset);
            mean += out[(size_t) i];
        }
        mean /= (float) points;

        float power = 0.0f;
        for (const float y : out)
            power += (y - mean) * (y - mean);
        const float rmsOut = std::sqrt (power / (float) points);
        const float rmsIn  = amplitude / std::sqrt (2.0f);
        return rmsOut > 1.0e-6f ? std::clamp (rmsIn / rmsOut, 0.01f, 4.0f) : 1.0f;
    }
}
