// RealtimeSanitizer driver for Saturator.
//
// Exercises the real audio callback under clang's -fsanitize=realtime so any
// allocation / lock / syscall on the audio thread becomes a hard failure.
// Saturator is an audio effect (no MIDI), so we drive it with a signal and an
// empty MidiBuffer, sweeping every control (and every CHARACTER, so the
// crossfade between curves runs) while it plays.

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "ParamIDs.h"
#include <cmath>
#include <cstdio>

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    SaturatorAudioProcessor proc;
    const double sr = 48000.0;
    const int    bs = 512;
    proc.prepareToPlay (sr, bs);

    auto& state = proc.getState();
    juce::AudioBuffer<float> buffer (2, bs);
    const int   blocks = (int) (sr / bs) * 2;          // ~2 s of callbacks
    const float freq   = 220.0f;
    double      phase  = 0.0;
    const double inc   = 2.0 * juce::MathConstants<double>::pi * freq / sr;

    for (int b = 0; b < blocks; ++b)
    {
        // Move every control while it plays: the smoothers, AUTO GAIN's
        // recalculation and the CHARACTER crossfade all run on the audio thread.
        const float sweep = (float) b / (float) blocks;
        *state.getRawParameterValue (ParamID::drive)     = sweep;
        *state.getRawParameterValue (ParamID::character) = (float) ((b / 8) % 4);
        *state.getRawParameterValue (ParamID::bias)      = 1.0f - sweep;
        *state.getRawParameterValue (ParamID::tone)      = 2.0f * sweep - 1.0f;
        *state.getRawParameterValue (ParamID::mix)       = 0.5f + 0.5f * sweep;
        *state.getRawParameterValue (ParamID::autoGain)  = (b / 16) % 2 == 0 ? 1.0f : 0.0f;

        for (int n = 0; n < bs; ++n)
        {
            const float s = (float) std::sin (phase);
            phase += inc;
            if (phase > 2.0 * juce::MathConstants<double>::pi)
                phase -= 2.0 * juce::MathConstants<double>::pi;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, n, s * 0.5f);
        }

        juce::MidiBuffer midi;                          // effect: stays empty
        proc.processBlock (buffer, midi);               // exercises the annotated DSP
        if (b % 4 == 0)
            proc.takeMeters();                          // the editor's read, from the audio thread here
    }

    std::printf ("PASS: %d blocks with every control and character sweeping, no RT-safety violations\n", blocks);
    return 0;
}
