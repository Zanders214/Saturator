#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <vector>

#include "RtSafety.h"
#include "SaturatorCurves.h"

/**
    SaturatorEngine: the host-agnostic DSP core.

    The chain, per block:

        input ──┬──> 4x up ─> DRIVE + BIAS ─> curve ─> 4x down ─> DC block ─> TONE ─> AUTO GAIN ──┐
                └──────────────────── dry, delayed by the oversampling's latency ─────────── MIX ──┴─> OUTPUT

    The curve runs at four times the sample rate, so the harmonics it makes above
    the original Nyquist are filtered out instead of folding back down as
    aliasing. The dry signal is delayed by exactly the oversampling's (whole
    sample) latency, so MIX blends the two in phase; the processor reports that
    latency to the host.

    Every control is smoothed (DRIVE and BIAS at the oversampled rate), and a
    change of CHARACTER crossfades from the old curve to the new one over 10 ms,
    so automating any of them doesn't click.

    Message thread: prepare(), reset() and the setters may be called from any
    thread between or during blocks (they only store atomics). Audio thread:
    process(), which allocates nothing and takes no locks.
*/
class SaturatorEngine
{
public:
    using Character = SaturatorCurves::Character;

    static constexpr int oversamplingStages = 2;   // 2^2 = 4x
    static constexpr int oversamplingFactor = 1 << oversamplingStages;

    SaturatorEngine() = default;

    void prepare (double newSampleRate, int numChannels, int maxBlockSize)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        channels   = juce::jmax (1, numChannels);
        maxBlock   = juce::jmax (1, maxBlockSize);

        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            (size_t) channels, (size_t) oversamplingStages,
            juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        oversampling->initProcessing ((size_t) maxBlock);
        latency = juce::roundToInt (oversampling->getLatencyInSamples());

        mixer.prepare ({ sampleRate, (juce::uint32) maxBlock, (juce::uint32) channels });
        mixer.setMixingRule (juce::dsp::DryWetMixingRule::linear);
        mixer.setWetLatency ((float) latency);

        const auto osSize = (size_t) (maxBlock * oversamplingFactor);
        driveBuffer.assign (osSize, 1.0f);
        offsetBuffer.assign (osSize, 0.0f);
        blendBuffer.assign (osSize, 1.0f);
        state.assign ((size_t) channels, ChannelState {});

        const double osRate = sampleRate * oversamplingFactor;
        drive.reset (osRate, 0.03);
        offset.reset (osRate, 0.03);
        toneHigh.reset (sampleRate, 0.03);
        toneLow.reset (sampleRate, 0.03);
        makeup.reset (sampleRate, 0.05);
        outputGain.reset (sampleRate, 0.03);

        crossfadeLength = juce::jmax (1, juce::roundToInt (osRate * 0.01));
        dcCoefficient   = (float) std::exp (-2.0 * juce::MathConstants<double>::pi * 10.0 / sampleRate);
        toneCoefficient = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi
                                                   * SaturatorCurves::tonePivotHz / sampleRate));
        prepared = true;
        reset();
    }

    /** Clears every filter and delay, and jumps each control to its target. */
    void reset()
    {
        if (! prepared)
            return;

        // The controls first: the mixer's reset() then snaps MIX to its target.
        readControls();
        oversampling->reset();
        mixer.reset();
        std::fill (state.begin(), state.end(), ChannelState {});

        character = targetCharacter;
        previousCharacter = character;
        crossfadeLeft = 0;
        drive.setCurrentAndTargetValue (drive.getTargetValue());
        offset.setCurrentAndTargetValue (offset.getTargetValue());
        toneHigh.setCurrentAndTargetValue (toneHigh.getTargetValue());
        toneLow.setCurrentAndTargetValue (toneLow.getTargetValue());
        makeup.setCurrentAndTargetValue (makeup.getTargetValue());
        outputGain.setCurrentAndTargetValue (outputGain.getTargetValue());
    }

    // --- Controls (any thread) -------------------------------------------------------

    void setDrive (float drive01) noexcept          { driveAmount.store (juce::jlimit (0.0f, 1.0f, drive01)); }
    void setCharacter (Character c) noexcept        { characterIndex.store ((int) c); }
    void setBias (float bias01) noexcept            { biasAmount.store (juce::jlimit (0.0f, 1.0f, bias01)); }
    void setTone (float tone) noexcept              { toneAmount.store (juce::jlimit (-1.0f, 1.0f, tone)); }
    void setMix (float mix01) noexcept              { mixAmount.store (juce::jlimit (0.0f, 1.0f, mix01)); }
    void setOutputDb (float db) noexcept            { outputDb.store (db); }
    void setAutoGain (bool on) noexcept             { autoGainOn.store (on); }

    /** The delay the engine adds, in samples at the host's rate. */
    int getLatencySamples() const noexcept { return latency; }

    // --- Meters (audio thread writes, one reader takes them) --------------------------

    struct Meters
    {
        float input  = 0.0f;   // peak of the input, linear
        float output = 0.0f;   // peak of the output, linear
        float heat   = 0.0f;   // how hard the curve is pushed, 0..1 (SaturatorCurves::heat)
    };

    /** The loudest of each since the last call, and starts over. For one reader (the editor). */
    Meters takeMeters() noexcept
    {
        return { inputPeak.exchange (0.0f), outputPeak.exchange (0.0f), heatPeak.exchange (0.0f) };
    }

    // --- Audio --------------------------------------------------------------------------

    void process (juce::AudioBuffer<float>& buffer) SATURATOR_RT_NONBLOCKING
    {
        if (! prepared)
            return;

        const int numChannels = juce::jmin (buffer.getNumChannels(), channels);
        const int numSamples  = buffer.getNumSamples();
        if (numChannels <= 0 || numSamples <= 0)
            return;

        readControls();

        juce::dsp::AudioBlock<float> whole (buffer.getArrayOfWritePointers(), (size_t) numChannels, (size_t) numSamples);
        for (int start = 0; start < numSamples; start += maxBlock)
        {
            const int count = juce::jmin (maxBlock, numSamples - start);
            processChunk (whole.getSubBlock ((size_t) start, (size_t) count));
        }
    }

private:
    struct ChannelState
    {
        float dcIn  = 0.0f;   // DC blocker: last input and output
        float dcOut = 0.0f;
        float toneLowpass = 0.0f;
    };

    /** Turns the controls into the smoothers' targets. */
    void readControls() noexcept
    {
        const auto c       = SaturatorCurves::characterFromIndex (characterIndex.load());
        const float gain   = SaturatorCurves::driveGain (driveAmount.load());
        const float shift  = SaturatorCurves::biasOffset (biasAmount.load());
        const float tiltDb = SaturatorCurves::toneDb (toneAmount.load());
        const bool  autoOn = autoGainOn.load();

        if (c != targetCharacter)
            targetCharacter = c;

        drive.setTargetValue (gain);
        offset.setTargetValue (shift);
        toneHigh.setTargetValue (SaturatorCurves::dbToGain (0.5f * tiltDb));
        toneLow.setTargetValue (SaturatorCurves::dbToGain (-0.5f * tiltDb));
        outputGain.setTargetValue (SaturatorCurves::dbToGain (outputDb.load()));
        mixer.setWetMixProportion (mixAmount.load());

        // AUTO GAIN's level only changes with the curve's settings, so it is
        // worked out again only when one of them has.
        if (c != makeupFor.character || ! juce::exactlyEqual (gain, makeupFor.gain)
            || ! juce::exactlyEqual (shift, makeupFor.offset) || autoOn != makeupFor.on)
        {
            makeupFor = { c, gain, shift, autoOn };
            makeup.setTargetValue (autoOn ? SaturatorCurves::autoGain (c, gain, shift) : 1.0f);
        }
    }

    void processChunk (juce::dsp::AudioBlock<float> block) noexcept
    {
        const auto numChannels = block.getNumChannels();
        const auto numSamples  = block.getNumSamples();

        storeMax (inputPeak, peakOf (block));
        mixer.pushDrySamples (block);

        // --- the curve, at four times the rate ----------------------------------------
        auto up = oversampling->processSamplesUp (block);
        const auto osSamples = up.getNumSamples();

        if (character != targetCharacter && crossfadeLeft == 0)
        {
            previousCharacter = character;
            character         = targetCharacter;
            crossfadeLeft     = crossfadeLength;
        }

        for (size_t i = 0; i < osSamples; ++i)
        {
            driveBuffer[i]  = drive.getNextValue();
            offsetBuffer[i] = offset.getNextValue();
            if (crossfadeLeft > 0)
                --crossfadeLeft;
            blendBuffer[i] = 1.0f - (float) crossfadeLeft / (float) crossfadeLength;
        }
        const bool blending = blendBuffer[0] < 1.0f;

        float drivenPeak = 0.0f;
        for (size_t ch = 0; ch < numChannels; ++ch)
        {
            auto* data = up.getChannelPointer (ch);
            for (size_t i = 0; i < osSamples; ++i)
            {
                const float u = driveBuffer[i] * data[i];
                drivenPeak = juce::jmax (drivenPeak, std::abs (u));
                float y = SaturatorCurves::saturate (character, u, offsetBuffer[i]);
                if (blending)
                {
                    const float old = SaturatorCurves::saturate (previousCharacter, u, offsetBuffer[i]);
                    y = old + blendBuffer[i] * (y - old);
                }
                data[i] = y;
            }
        }

        oversampling->processSamplesDown (block);
        storeMax (heatPeak, SaturatorCurves::heat (character, drivenPeak, offset.getCurrentValue()));

        // --- DC block, TONE and AUTO GAIN at the host's rate -----------------------------
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float high = toneHigh.getNextValue();
            const float low  = toneLow.getNextValue();
            const float gain = makeup.getNextValue();
            for (size_t ch = 0; ch < numChannels; ++ch)
            {
                auto& s  = state[ch];
                float x  = block.getSample ((int) ch, (int) i);
                const float dc = x - s.dcIn + dcCoefficient * s.dcOut;
                s.dcIn  = x;
                s.dcOut = dc;
                s.toneLowpass += toneCoefficient * (dc - s.toneLowpass);
                x = low * s.toneLowpass + high * (dc - s.toneLowpass);
                block.setSample ((int) ch, (int) i, gain * x);
            }
        }

        mixer.mixWetSamples (block);

        // --- OUTPUT ---------------------------------------------------------------------
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float gain = outputGain.getNextValue();
            for (size_t ch = 0; ch < numChannels; ++ch)
                block.setSample ((int) ch, (int) i, gain * block.getSample ((int) ch, (int) i));
        }
        storeMax (outputPeak, peakOf (block));
    }

    static float peakOf (const juce::dsp::AudioBlock<float>& block) noexcept
    {
        float peak = 0.0f;
        for (size_t ch = 0; ch < block.getNumChannels(); ++ch)
        {
            const auto* data = block.getChannelPointer (ch);
            for (size_t i = 0; i < block.getNumSamples(); ++i)
                peak = juce::jmax (peak, std::abs (data[i]));
        }
        return peak;
    }

    static void storeMax (std::atomic<float>& target, float value) noexcept
    {
        auto current = target.load();
        while (value > current && ! target.compare_exchange_weak (current, value))
        {
            // current now holds the latest value; try again while ours is larger
        }
    }

    // Controls, written by any thread.
    std::atomic<float> driveAmount { 0.25f };
    std::atomic<int>   characterIndex { 0 };
    std::atomic<float> biasAmount { 0.0f };
    std::atomic<float> toneAmount { 0.0f };
    std::atomic<float> mixAmount { 1.0f };
    std::atomic<float> outputDb { 0.0f };
    std::atomic<bool>  autoGainOn { true };

    // Meters, written by the audio thread.
    std::atomic<float> inputPeak { 0.0f };
    std::atomic<float> outputPeak { 0.0f };
    std::atomic<float> heatPeak { 0.0f };

    // Audio-thread state.
    double sampleRate = 44100.0;
    int    channels   = 2;
    int    maxBlock   = 512;
    int    latency    = 0;
    bool   prepared   = false;

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::dsp::DryWetMixer<float> mixer { 64 };

    Character targetCharacter   = Character::tape;
    Character character         = Character::tape;
    Character previousCharacter = Character::tape;
    int crossfadeLeft   = 0;
    int crossfadeLength = 1;

    struct MakeupKey
    {
        Character character = Character::tape;
        float gain   = -1.0f;
        float offset = -1.0f;
        bool  on     = false;
    };
    MakeupKey makeupFor;

    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> drive { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>         offset { 0.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> toneHigh { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> toneLow { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> makeup { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outputGain { 1.0f };

    std::vector<float> driveBuffer;
    std::vector<float> offsetBuffer;
    std::vector<float> blendBuffer;
    std::vector<ChannelState> state;
    float dcCoefficient   = 0.999f;
    float toneCoefficient = 0.1f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaturatorEngine)
};
