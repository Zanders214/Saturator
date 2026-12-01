/*
    SaturatorEngine unit tests.

    Headless and framework-free: plain check() asserts plus an int main() that
    returns non-zero on failure, so it runs on any platform without a display and
    plugs straight into CTest. The curves get the most coverage (their shape is
    the sound), backed by whole-engine tests that measure harmonics, latency,
    levels and stability through the real oversampled chain.
*/

#include "SaturatorEngine.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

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

using Character = SaturatorCurves::Character;
constexpr std::array<Character, 4> allCharacters { Character::tape, Character::tube, Character::clip, Character::fold };

std::string nameOf (Character c) { return SaturatorCurves::characterNames[(size_t) c]; }

constexpr double kRate  = 48000.0;
constexpr int    kBlock = 512;

/** A sine at `freq` Hz and `amplitude`, `numSamples` long, on every channel. */
juce::AudioBuffer<float> makeSine (double freq, float amplitude, int numSamples, int numChannels = 2)
{
    juce::AudioBuffer<float> buffer (numChannels, numSamples);
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numSamples; ++i)
            buffer.setSample (ch, i, amplitude * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freq * i / kRate));
    return buffer;
}

/** Runs `input` through `engine` in host-sized blocks, in place. */
void run (SaturatorEngine& engine, juce::AudioBuffer<float>& input, int block = kBlock)
{
    for (int start = 0; start < input.getNumSamples(); start += block)
    {
        const int count = juce::jmin (block, input.getNumSamples() - start);
        juce::AudioBuffer<float> view (input.getArrayOfWritePointers(), input.getNumChannels(), start, count);
        engine.process (view);
    }
}

/** The amplitude of `freq` in channel 0 over [start, start + length) (a single-bin DFT). */
float amplitudeAt (const juce::AudioBuffer<float>& buffer, double freq, int start, int length)
{
    double re = 0.0, im = 0.0;
    for (int i = 0; i < length; ++i)
    {
        const double phase = 2.0 * juce::MathConstants<double>::pi * freq * (start + i) / kRate;
        re += buffer.getSample (0, start + i) * std::cos (phase);
        im += buffer.getSample (0, start + i) * std::sin (phase);
    }
    return (float) (2.0 * std::sqrt (re * re + im * im) / length);
}

float rms (const juce::AudioBuffer<float>& buffer, int start, int length)
{
    double sum = 0.0;
    for (int i = start; i < start + length; ++i)
        sum += (double) buffer.getSample (0, i) * buffer.getSample (0, i);
    return (float) std::sqrt (sum / length);
}

float mean (const juce::AudioBuffer<float>& buffer, int start, int length)
{
    double sum = 0.0;
    for (int i = start; i < start + length; ++i)
        sum += buffer.getSample (0, i);
    return (float) (sum / length);
}

void prepareEngine (SaturatorEngine& engine, Character c, float drive, float bias = 0.0f, bool autoGain = false)
{
    engine.setCharacter (c);
    engine.setDrive (drive);
    engine.setBias (bias);
    engine.setTone (0.0f);
    engine.setMix (1.0f);
    engine.setOutputDb (0.0f);
    engine.setAutoGain (autoGain);
    engine.prepare (kRate, 2, kBlock);
}

// ---- The curves -----------------------------------------------------------------
void testCurvesPassThroughZero()
{
    std::printf ("Curves pass through zero with unity slope:\n");
    for (const auto c : allCharacters)
    {
        check (approx (SaturatorCurves::shape (c, 0.0f), 0.0f, 1.0e-7f), nameOf (c) + ": silence stays silent");
        const float slope = (SaturatorCurves::shape (c, 1.0e-3f) - SaturatorCurves::shape (c, -1.0e-3f)) / 2.0e-3f;
        check (approx (slope, 1.0f, 2.0e-3f), nameOf (c) + ": a quiet signal comes out at the level it went in");
        check (approx (SaturatorCurves::saturate (c, 0.0f, 0.3f), 0.0f, 1.0e-6f), nameOf (c) + ": BIAS takes its own shift back out");
    }
}

void testCurvesAreBounded()
{
    std::printf ("Curves are bounded:\n");
    for (const auto c : allCharacters)
    {
        float lowest = 0.0f, highest = 0.0f;
        bool finite = true;
        for (float u = -100.0f; u <= 100.0f; u += 0.01f)
        {
            const float y = SaturatorCurves::shape (c, u);
            finite = finite && std::isfinite (y);
            lowest  = std::min (lowest, y);
            highest = std::max (highest, y);
        }
        check (finite && highest <= 1.0f + 1.0e-6f && lowest >= -1.0f - 1.0e-6f,
               nameOf (c) + ": stays within full scale however hard it's driven");
    }
    check (approx (SaturatorCurves::tube (-100.0f), -2.0f / 3.0f, 1.0e-4f), "TUBE's negative half flattens at -2/3");
    check (juce::exactlyEqual (SaturatorCurves::clip (5.0f), 1.0f) && juce::exactlyEqual (SaturatorCurves::clip (-5.0f), -1.0f),
           "CLIP has a hard ceiling at full scale");
}

void testCurveShapes()
{
    std::printf ("Curve shapes:\n");
    for (const auto c : { Character::tape, Character::tube, Character::clip })
    {
        bool rising = true;
        for (float u = -10.0f; u < 10.0f; u += 0.01f)
            rising = rising && SaturatorCurves::shape (c, u + 0.01f) >= SaturatorCurves::shape (c, u) - 1.0e-7f;
        check (rising, nameOf (c) + ": never turns back down");
    }

    for (const auto c : { Character::tape, Character::clip, Character::fold })
    {
        bool odd = true;
        for (float u = 0.0f; u < 10.0f; u += 0.05f)
            odd = odd && approx (SaturatorCurves::shape (c, -u), -SaturatorCurves::shape (c, u), 1.0e-6f);
        check (odd, nameOf (c) + ": symmetric (odd harmonics only)");
    }
    check (! approx (SaturatorCurves::tube (-1.0f), -SaturatorCurves::tube (1.0f), 0.05f), "TUBE: asymmetric");

    // CLIP: straight up to its knee, then smooth into the ceiling.
    check (approx (SaturatorCurves::clip (0.8f), 0.8f, 1.0e-6f), "CLIP: straight up to 0.8");
    const float justInside  = SaturatorCurves::clip (1.2f - 1.0e-4f);
    check (approx (justInside, 1.0f, 1.0e-4f), "CLIP: its knee meets the ceiling without a step");
    const float kneeSlope = (SaturatorCurves::clip (0.8f + 1.0e-4f) - SaturatorCurves::clip (0.8f - 1.0e-4f)) / 2.0e-4f;
    check (approx (kneeSlope, 1.0f, 2.0e-3f), "CLIP: and enters the knee without a kink");

    check (SaturatorCurves::fold (3.0f) < SaturatorCurves::fold (1.5f), "FOLD: past full scale the wave folds back");
}

void testHeatAndAutoGain()
{
    std::printf ("Heat and auto gain:\n");
    for (const auto c : allCharacters)
    {
        check (juce::exactlyEqual (SaturatorCurves::heat (c, 0.0f), 0.0f), nameOf (c) + ": no signal, no heat");
        check (SaturatorCurves::heat (c, 0.01f) < 0.01f, nameOf (c) + ": a quiet signal barely heats the curve");
        check (SaturatorCurves::heat (c, 4.0f) > 0.5f, nameOf (c) + ": +12 dB over full scale heats it well past half");
    }
    check (SaturatorCurves::heat (Character::tape, 2.0f) > SaturatorCurves::heat (Character::tape, 1.0f),
           "pushing harder heats it more");

    for (const auto c : allCharacters)
    {
        const float clean = SaturatorCurves::autoGain (c, 1.0f, 0.0f);
        const float hot   = SaturatorCurves::autoGain (c, SaturatorCurves::driveGain (1.0f), 0.0f);
        check (approx (clean, 1.0f, 0.19f), nameOf (c) + ": with no drive AUTO GAIN changes the level by 1.5 dB at most");
        check (hot < 0.5f && hot >= 0.01f, nameOf (c) + ": at full drive it turns the level well down");
    }
    check (approx (SaturatorCurves::driveDb (1.0f), 36.0f, 1.0e-4f) && approx (SaturatorCurves::driveGain (0.0f), 1.0f, 1.0e-6f),
           "DRIVE spans 0 to +36 dB");
    check (approx (SaturatorCurves::toneDb (-1.0f), -6.0f, 1.0e-6f) && approx (SaturatorCurves::biasOffset (1.0f), 0.5f, 1.0e-6f),
           "TONE spans -6..+6 dB and BIAS up to half of full scale");
    check (SaturatorCurves::characterFromIndex (9) == Character::fold && SaturatorCurves::characterFromIndex (-3) == Character::tape,
           "a character index out of range is clamped");
    check (juce::exactlyEqual (SaturatorCurves::gainToDb (0.0f), -120.0f) && approx (SaturatorCurves::gainToDb (1.0f), 0.0f, 1.0e-6f),
           "gainToDb: silence sits at its floor, unity at 0 dB");
}

// ---- The engine -------------------------------------------------------------------
void testLatencyAndDryPath()
{
    std::printf ("Latency and the dry path:\n");
    SaturatorEngine engine;
    prepareEngine (engine, Character::clip, 1.0f);
    engine.setMix (0.0f);
    engine.reset();

    const int latency = engine.getLatencySamples();
    check (latency > 0 && latency < 64, "the oversampling adds a few samples of latency (" + std::to_string (latency) + ")");

    auto input  = makeSine (440.0, 0.5f, kBlock * 8);
    auto output = input;
    run (engine, output);

    float worst = 0.0f;
    for (int i = latency; i < output.getNumSamples(); ++i)
        worst = std::max (worst, std::abs (output.getSample (0, i) - input.getSample (0, i - latency)));
    check (worst < 1.0e-5f, "MIX 0%: the clean signal, delayed by exactly the reported latency (off by " + std::to_string (worst) + ")");
}

void testWetIsInPhaseWithDry()
{
    std::printf ("Wet and dry line up:\n");
    // A quiet sine barely touches the curve, so the wet path should match the
    // (latency-delayed) dry one and a 50/50 MIX shouldn't comb-filter.
    SaturatorEngine engine;
    prepareEngine (engine, Character::tape, 0.0f);
    engine.setMix (0.5f);
    engine.reset();

    auto input  = makeSine (1000.0, 0.01f, kBlock * 16);
    auto output = input;
    run (engine, output);
    const int start = kBlock * 8, length = kBlock * 8;
    const float in  = amplitudeAt (input, 1000.0, start, length);
    const float out = amplitudeAt (output, 1000.0, start, length);
    check (approx (out / in, 1.0f, 0.02f), "MIX 50% on a clean signal keeps its level (no comb filtering)");
}

void testHarmonics()
{
    std::printf ("Harmonics:\n");
    const double f = 1000.0;
    const int start = kBlock * 8, length = 9600;   // a whole number of cycles of f

    auto measure = [&] (Character c, float drive, float bias)
    {
        SaturatorEngine engine;
        prepareEngine (engine, c, drive, bias);
        auto buffer = makeSine (f, 0.5f, start + length);
        run (engine, buffer);
        struct { float h1, h2, h3; } h { amplitudeAt (buffer, f, start, length), amplitudeAt (buffer, 2 * f, start, length),
                                         amplitudeAt (buffer, 3 * f, start, length) };
        return h;
    };

    const auto tape = measure (Character::tape, 0.4f, 0.0f);
    check (tape.h3 > 0.05f * tape.h1, "TAPE driven makes a strong 3rd harmonic");
    check (tape.h2 < 0.01f * tape.h1, "TAPE with no BIAS makes next to no 2nd (symmetric)");

    const auto biased = measure (Character::tape, 0.4f, 0.6f);
    check (biased.h2 > 0.03f * biased.h1, "BIAS adds a 2nd harmonic to TAPE");

    const auto tube = measure (Character::tube, 0.4f, 0.0f);
    check (tube.h2 > 0.05f * tube.h1, "TUBE makes even harmonics by itself");

    const auto clean = measure (Character::tape, 0.0f, 0.0f);
    const auto hot   = measure (Character::tape, 0.8f, 0.0f);
    check (hot.h3 / hot.h1 > 4.0f * clean.h3 / clean.h1, "more DRIVE, more harmonics");
}

void testAliasingIsFiltered()
{
    std::printf ("Oversampling:\n");
    // A hard-clipped 7 kHz sine makes harmonics at 21, 35, 49 kHz...; without
    // oversampling 35 kHz would fold back to 13 kHz at 48 kHz.
    SaturatorEngine engine;
    prepareEngine (engine, Character::clip, 0.8f);
    const int start = kBlock * 8, length = 9600;
    auto buffer = makeSine (7000.0, 0.5f, start + length);
    run (engine, buffer);
    const float fundamental = amplitudeAt (buffer, 7000.0, start, length);
    const float alias       = amplitudeAt (buffer, 13000.0, start, length);
    check (alias < 0.01f * fundamental, "the 5th harmonic of a 7 kHz tone doesn't fold back to 13 kHz (below -40 dB)");
}

void testDcIsRemoved()
{
    std::printf ("DC:\n");
    for (const auto c : allCharacters)
    {
        SaturatorEngine engine;
        prepareEngine (engine, c, 0.7f, 1.0f);
        auto buffer = makeSine (200.0, 0.5f, (int) kRate * 2);
        run (engine, buffer);
        const int length = (int) kRate / 2;
        check (std::abs (mean (buffer, buffer.getNumSamples() - length, length)) < 0.01f,
               nameOf (c) + " with full BIAS: no DC offset reaches the output");
    }
}

void testAutoGainHoldsTheLevel()
{
    std::printf ("Auto gain:\n");
    for (const auto c : allCharacters)
    {
        float lowest = 1.0e9f, highest = 0.0f;
        for (const float drive : { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f })
        {
            SaturatorEngine engine;
            prepareEngine (engine, c, drive, 0.0f, true);
            auto buffer = makeSine (500.0, 0.25f, kBlock * 24);
            run (engine, buffer);
            const float level = SaturatorCurves::gainToDb (rms (buffer, kBlock * 16, kBlock * 8) / (0.25f / std::sqrt (2.0f)));
            lowest  = std::min (lowest, level);
            highest = std::max (highest, level);
        }
        check (lowest > -3.0f && highest < 3.0f,
               nameOf (c) + ": a -12 dBFS sine stays within 3 dB of its level from no drive to full ("
                   + std::to_string (lowest) + " .. " + std::to_string (highest) + " dB)");
    }
}

void testToneAndOutput()
{
    std::printf ("Tone and output:\n");
    auto level = [] (float tone, double freq, float outputDb)
    {
        SaturatorEngine engine;
        prepareEngine (engine, Character::tape, 0.0f);
        engine.setTone (tone);
        engine.setOutputDb (outputDb);
        engine.reset();
        auto buffer = makeSine (freq, 0.01f, kBlock * 24);
        run (engine, buffer);
        return amplitudeAt (buffer, freq, kBlock * 16, 4800);
    };

    const float flatHigh   = level (0.0f, 10000.0, 0.0f);
    const float brightHigh = level (1.0f, 10000.0, 0.0f);
    const float brightLow  = level (1.0f, 50.0, 0.0f);
    const float flatLow    = level (0.0f, 50.0, 0.0f);
    check (SaturatorCurves::gainToDb (brightHigh / flatHigh) > 2.0f, "TONE right lifts the treble");
    check (SaturatorCurves::gainToDb (brightLow / flatLow) < -2.0f, "and lowers the bass");
    check (approx (level (-1.0f, 10000.0, 0.0f) / flatHigh * brightHigh / flatHigh, 1.0f, 0.05f),
           "TONE left is the mirror image of right");

    const float louder = level (0.0f, 1000.0, 6.0f) / level (0.0f, 1000.0, 0.0f);
    check (approx (SaturatorCurves::gainToDb (louder), 6.0f, 0.1f), "OUTPUT +6 dB is 6 dB louder");
}

void testStabilityAndMeters()
{
    std::printf ("Stability and meters:\n");
    SaturatorEngine engine;
    prepareEngine (engine, Character::fold, 1.0f, 1.0f);
    engine.setTone (1.0f);
    engine.setOutputDb (12.0f);
    engine.reset();

    juce::Random random (7);
    juce::AudioBuffer<float> buffer (2, kBlock * 40);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample (ch, i, 2.0f * (random.nextFloat() * 2.0f - 1.0f));   // +6 dBFS noise

    // Odd block sizes, including one larger than prepared, and a mid-stream
    // CHARACTER change (the crossfade).
    int start = 0;
    int block = 7;
    while (start < buffer.getNumSamples())
    {
        const int count = juce::jmin (block, buffer.getNumSamples() - start);
        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), 2, start, count);
        engine.process (view);
        start += count;
        block = block == 7 ? 1500 : (block == 1500 ? 333 : 7);
        if (start > buffer.getNumSamples() / 2)
            engine.setCharacter (Character::clip);
    }

    bool finite = true;
    float peak = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            finite = finite && std::isfinite (buffer.getSample (ch, i));
            peak = std::max (peak, std::abs (buffer.getSample (ch, i)));
        }
    check (finite, "hot noise, every control at its extreme, odd blocks: no NaN or infinity");
    check (peak < 16.0f, "and the output stays bounded (peak " + std::to_string (peak) + ")");

    const auto meters = engine.takeMeters();
    check (meters.input > 1.5f && meters.output > 0.0f && meters.heat > 0.5f, "the meters saw the input, the output and the heat");
    const auto again = engine.takeMeters();
    check (juce::exactlyEqual (again.input + again.output + again.heat, 0.0f), "taking the meters starts them over");
}

void testCharacterChangeIsSmooth()
{
    std::printf ("Character changes:\n");
    SaturatorEngine engine;
    prepareEngine (engine, Character::tape, 0.5f);
    auto buffer = makeSine (100.0, 0.5f, kBlock * 20);
    juce::AudioBuffer<float> head (buffer.getArrayOfWritePointers(), 2, 0, kBlock * 16);
    run (engine, head);

    // Switch to FOLD and look at the biggest sample-to-sample step: a hard switch
    // would jump; the crossfade keeps the steps about as small as the wave's own.
    engine.setCharacter (Character::fold);
    juce::AudioBuffer<float> tail (buffer.getArrayOfWritePointers(), 2, kBlock * 16, kBlock * 4);
    run (engine, tail);
    float step = 0.0f;
    for (int i = 1; i < tail.getNumSamples(); ++i)
        step = std::max (step, std::abs (tail.getSample (0, i) - tail.getSample (0, i - 1)));
    check (step < 0.1f, "switching TAPE to FOLD mid-signal doesn't click (largest step " + std::to_string (step) + ")");

    SaturatorEngine unprepared;
    juce::AudioBuffer<float> silence (2, 64);
    silence.clear();
    unprepared.process (silence);
    unprepared.reset();
    check (juce::exactlyEqual (silence.getMagnitude (0, 64), 0.0f), "an engine that wasn't prepared leaves the audio alone");
}

void testMono()
{
    std::printf ("Mono:\n");
    SaturatorEngine engine;
    engine.setDrive (0.5f);
    engine.prepare (kRate, 1, kBlock);
    auto buffer = makeSine (440.0, 0.5f, kBlock * 4, 1);
    run (engine, buffer);
    check (buffer.getMagnitude (0, kBlock * 2, kBlock * 2) > 0.1f, "a mono engine processes its one channel");

    // A buffer with more channels than prepared: the extra one is left as it is.
    auto wide = makeSine (440.0, 0.5f, kBlock, 2);
    const auto untouched = wide.getSample (1, 100);
    engine.process (wide);
    check (juce::exactlyEqual (wide.getSample (1, 100), untouched), "channels beyond those prepared pass through");
}
} // namespace

int main()
{
    std::printf ("SaturatorEngine tests\n=====================\n");

    testCurvesPassThroughZero();
    testCurvesAreBounded();
    testCurveShapes();
    testHeatAndAutoGain();
    testLatencyAndDryPath();
    testWetIsInPhaseWithDry();
    testHarmonics();
    testAliasingIsFiltered();
    testDcIsRemoved();
    testAutoGainHoldsTheLevel();
    testToneAndOutput();
    testStabilityAndMeters();
    testCharacterChangeIsSmooth();
    testMono();

    std::printf ("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    return failures == 0 ? 0 : 1;
}
