#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>

#include "PluginProcessor.h"
#include "LevelStrip.h"
#include "PresetButton.h"
#include "SaturatorLookAndFeel.h"
#include "TransferMeter.h"
#include "Zanders/ZandersThemeSwitch.h"

/**
    SaturatorAudioProcessorEditor, in the Zanders Plugins Designs rack look.

    A brushed-metal faceplate (light) or black anodised one (dark), 360 x 590
    at 1x, top to bottom:

      1. the header: wordmark, preset window, AUTO GAIN key, and the theme
         switch centred under AUTO GAIN;
      2. the DRIVE knob (the design system's big knob, 172 px);
      3. an LED strip: IN, HEAT and OUT;
      4. four push keys for the CHARACTER: TAPE, TUBE, CLIP, FOLD (the lamp of
         the one in use is lit);
      5. the TRANSFER meter: the curve as an LED meter, lit up to the input;
      6. an engraved divider, then TONE and BIAS, then MIX and OUTPUT faders.

    Everything is drawn natively (no WebView) and scales proportionally from
    the 360 px design, 1x to 2x.
*/
class SaturatorAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                            private juce::Timer,
                                            private Zanders::ThemeManager::Listener
{
public:
    explicit SaturatorAudioProcessorEditor (SaturatorAudioProcessor&);
    ~SaturatorAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr float designWidth  = 360.0f;
    static constexpr float designHeight = 590.0f;

private:
    void timerCallback() override;
    void themeChanged() override;
    void paintHeader (juce::Graphics&, float scale) const;
    void paintFaderLabels (juce::Graphics&, float scale) const;
    void chooseCharacter (int index);
    void showCharacter();

    SaturatorAudioProcessor& processorRef;
    SaturatorLookAndFeel     look;

    juce::Slider driveSlider;

    // The faders, in the order they're laid out: TONE, BIAS (top row), MIX, OUTPUT.
    static constexpr int numFaders = 4;
    std::array<juce::Slider, numFaders> faders;

    std::array<juce::TextButton, SaturatorCurves::numCharacters> characterKeys;
    juce::TextButton autoGainKey;

    LevelStrip    levels;
    TransferMeter transfer;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;
    struct Attachments
    {
        std::unique_ptr<SliderAttachment> drive;
        std::array<std::unique_ptr<SliderAttachment>, numFaders> faders;
        std::unique_ptr<ButtonAttachment> autoGain;
    };
    Attachments attachments;

    // Painted regions computed by resized() and read back by paint().
    struct Layout
    {
        juce::Rectangle<int> header;
        std::array<juce::Rectangle<int>, numFaders> faderLabels;
        int dividerY = 0;
    };
    Layout layout;

    // The meters as shown: a peak jumps up and falls back at 20 dB a second.
    struct Shown
    {
        float input  = 0.0f;
        float heat   = 0.0f;
        float output = 0.0f;
        double lastTick = 0.0;
        int    character = -1;
    };
    Shown shown;

    float uiScale = 1.0f;

    // The faceplate's own parts: the header's preset window, the theme switch,
    // the cached plate and the tooltips.
    struct Face
    {
        Face (SaturatorAudioProcessor& p, juce::LookAndFeel& keys, juce::Component& editor)
            : presets (p, keys), tooltips (&editor, 600) {}

        PresetButton              presets;
        Zanders::ThemeSwitch      themeSwitch;
        Zanders::Draw::PlateCache plate;
        juce::TooltipWindow       tooltips;
    };
    Face face;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SaturatorAudioProcessorEditor)
};
