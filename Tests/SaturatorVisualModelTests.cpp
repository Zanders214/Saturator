/*
    SaturatorVisualModel tests: the numbers behind the editor's meters.

    No JUCE at all, like the model itself. They pin the TRANSFER meter to the
    curves the engine runs (SaturatorCurves), so the picture can't drift from
    the sound.
*/

#include "SaturatorVisualModel.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace
{
int failures = 0;

void check (bool condition, const std::string& message)
{
    std::printf ("  [%s] %s\n", condition ? "PASS" : "FAIL", message.c_str());
    if (! condition)
        ++failures;
}

bool approx (float a, float b, float tolerance) { return std::abs (a - b) <= tolerance; }

using M = SaturatorVisualModel;
using Character = SaturatorCurves::Character;

void testColumns()
{
    std::printf ("Columns:\n");
    check (approx (M::columnInputDb (0), -36.0f, 1.0e-5f) && approx (M::columnInputDb (M::numColumns - 1), 0.0f, 1.0e-5f),
           "the columns span -36 to 0 dBFS");
    check (approx (M::columnInputDb (-4), -36.0f, 1.0e-5f) && approx (M::columnInputDb (99), 0.0f, 1.0e-5f),
           "an index out of range is clamped");

    // No drive: quiet columns rise in a straight diagonal (input = output).
    bool diagonal = true;
    for (int i = 0; i < 15; ++i)
    {
        const float expected = 0.06f + 0.94f * (M::columnInputDb (i) + 36.0f) / 36.0f;
        diagonal = diagonal && approx (M::columnHeight (Character::tape, 0.0f, 0.0f, false, i), expected, 0.01f);
    }
    check (diagonal, "with no DRIVE the quiet half of the meter is a straight diagonal");

    bool rising = true;
    for (int i = 1; i < M::numColumns; ++i)
        rising = rising && M::columnHeight (Character::tape, 0.6f, 0.0f, false, i)
                               >= M::columnHeight (Character::tape, 0.6f, 0.0f, false, i - 1) - 1.0e-6f;
    check (rising, "TAPE's columns never fall");

    const float quietClean = M::columnHeight (Character::clip, 0.0f, 0.0f, false, 5);
    const float quietHot   = M::columnHeight (Character::clip, 1.0f, 0.0f, false, 5);
    check (quietHot > quietClean, "DRIVE lifts the quiet columns");
    check (approx (M::columnHeight (Character::clip, 1.0f, 0.0f, false, M::numColumns - 1), 1.0f, 1.0e-4f),
           "and the loud ones hit the ceiling");

    // FOLD folds: somewhere the columns fall back down.
    bool falls = false;
    for (int i = 1; i < M::numColumns; ++i)
        falls = falls || M::columnHeight (Character::fold, 0.7f, 0.0f, false, i)
                             < M::columnHeight (Character::fold, 0.7f, 0.0f, false, i - 1) - 0.05f;
    check (falls, "FOLD's columns fall back down where the wave folds");

    // AUTO GAIN pulls a driven curve down.
    check (M::columnHeight (Character::tape, 1.0f, 0.0f, true, M::numColumns - 1)
               < M::columnHeight (Character::tape, 1.0f, 0.0f, false, M::numColumns - 1),
           "AUTO GAIN lowers the driven curve");

    bool floorShows = true;
    for (int i = 0; i < M::numColumns; ++i)
        floorShows = floorShows && M::columnHeight (Character::fold, 1.0f, 1.0f, true, i) >= 0.06f;
    check (floorShows, "every column shows at least its 6% floor");

    // The model and the curve agree.
    const float x = SaturatorCurves::dbToGain (-6.0f);
    const float g = SaturatorCurves::driveGain (0.5f);
    const float expected = SaturatorCurves::gainToDb (std::abs (SaturatorCurves::saturate (Character::tape, g * x, 0.0f)));
    check (approx (M::outputDb (Character::tape, 0.5f, 0.0f, false, -6.0f), expected, 1.0e-4f),
           "the meter's output level is the engine's curve");
}

void testLighting()
{
    std::printf ("Lighting:\n");
    check (! M::columnLit (0, -120.0f), "silence lights nothing");
    check (M::columnLit (0, -36.0f) && ! M::columnLit (1, -36.0f), "-36 dBFS lights the first column");
    check (M::columnLit (M::numColumns - 1, 0.0f), "0 dBFS lights them all");

    int lit = 0;
    for (int i = 0; i < M::numColumns; ++i)
        lit += M::columnLit (i, -18.0f) ? 1 : 0;
    check (lit == 15, "-18 dBFS lights the first half");

    check (M::ledLevel (0.0f) == 0.0f, "an LED is off at zero");
    check (approx (M::ledLevel (0.25f), 0.6f, 1.0e-6f), "and at 0.2 + 1.6 x its intensity");
    check (approx (M::ledLevel (0.9f), 1.0f, 1.0e-6f), "capped at fully lit");
    check (M::levelIntensity (-60.0f) == 0.0f && approx (M::levelIntensity (-24.0f), 0.5f, 1.0e-6f)
               && M::levelIntensity (3.0f) == 1.0f,
           "level LEDs light from -48 dBFS to full at 0 dBFS");
}

void testBallistics()
{
    std::printf ("Ballistics:\n");
    check (approx (M::fall (0.1f, 0.5f, 0.033f), 0.5f, 1.0e-6f), "a louder peak shows at once");
    check (approx (M::fall (1.0f, 0.0f, 1.0f), 0.1f, 1.0e-4f), "and falls back at 20 dB a second");
    check (M::fall (1.0e-5f, 0.0f, 0.033f) == 0.0f, "down to nothing");
    check (approx (M::fall (0.5f, 0.0f, -1.0f), 0.5f, 1.0e-6f), "a frame going backwards doesn't lift it");
}
} // namespace

int main()
{
    std::printf ("SaturatorVisualModel tests\n==========================\n");

    testColumns();
    testLighting();
    testBallistics();

    std::printf ("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    return failures == 0 ? 0 : 1;
}
