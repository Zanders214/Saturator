#include "PluginEditor.h"
#include "ParamIDs.h"
#include "SaturatorTheme.h"
#include "SaturatorVisualModel.h"

#include <cmath>

using namespace Saturator;

namespace
{
    constexpr float kPanelPad = 26.0f;

    // The wordmark style (bold, 0.04 em), at 16 px rather than the design's 17.
    juce::Font wordmarkFont (float s) { return Fonts::sans (16.0f * s, true, 0.04f); }
    constexpr const char* kWordmarkHouse = "ZANDERS ";
    constexpr const char* kWordmarkName  = "Saturator";

    float paramValue (const SaturatorAudioProcessor& p, const char* id) { return p.getState().getRawParameterValue (id)->load(); }

    // The faders, in layout order (TONE, BIAS on the top row; MIX, OUTPUT under them).
    struct FaderSpec
    {
        const char* id;
        const char* name;
        const char* tooltip;
    };
    constexpr std::array<FaderSpec, 4> kFaders
    {{
        { ParamID::tone,   "TONE",   "Tilts the treble down (left) or up (right) by up to 6 dB, around 800 Hz. Double-click: flat." },
        { ParamID::bias,   "BIAS",   "Shifts the wave before the curve, so its two halves saturate differently: more even harmonics." },
        { ParamID::mix,    "MIX",    "How much of the saturated sound to blend with the clean signal. 100%: saturated only." },
        { ParamID::output, "OUTPUT", "The level out of Saturator, in dB." },
    }};

    constexpr std::array<const char*, SaturatorCurves::numCharacters> kCharacterTips
    {
        "TAPE: soft and symmetric, rounds the peaks off gently.",
        "TUBE: asymmetric, warm even harmonics.",
        "CLIP: straight up to a hard ceiling, bright and dense.",
        "FOLD: past full scale the wave folds back on itself, for new harmonics rather than a ceiling.",
    };
}

SaturatorAudioProcessorEditor::SaturatorAudioProcessorEditor (SaturatorAudioProcessor& p)
    : AudioProcessorEditor (&p),
      processorRef (p),
      transfer (p.getState()),
      face (p, look, *this)
{
    // Every child without a look of its own (text fields, menus, tooltips)
    // takes the editor's, which follows the theme.
    setLookAndFeel (&look);
    auto& state = p.getState();

    // --- DRIVE knob ------------------------------------------------------------
    driveSlider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
    // 270 degree sweep from 7:30 to 4:30. JUCE wants non-negative angles, so
    // -135..135 degrees is written as the identical 225..495.
    driveSlider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
    driveSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    driveSlider.setMouseDragSensitivity (220);   // ~220 px of travel for full range
    driveSlider.setDoubleClickReturnValue (true, state.getParameterRange (ParamID::drive)
                                                     .convertFrom0to1 (state.getParameter (ParamID::drive)->getDefaultValue()));
    SaturatorLookAndFeel::setDial (driveSlider, true);
    driveSlider.setName ("Drive");   // the dial's readout: DRIVE NN%
    driveSlider.setTooltip ("How hard the signal is pushed into the curve: 0 to +36 dB. Double-click: back to 25%.");
    addAndMakeVisible (driveSlider);
    attachments.drive = std::make_unique<SliderAttachment> (state, ParamID::drive, driveSlider);

    // --- TONE / BIAS / MIX / OUTPUT faders --------------------------------------
    for (size_t i = 0; i < faders.size(); ++i)
    {
        auto& fader = faders[i];
        const auto& spec = kFaders[i];
        fader.setSliderStyle (juce::Slider::LinearHorizontal);
        fader.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        fader.setDoubleClickReturnValue (true, state.getParameterRange (spec.id)
                                                   .convertFrom0to1 (state.getParameter (spec.id)->getDefaultValue()));
        fader.setTooltip (spec.tooltip);
        fader.setComponentID (spec.id);
        // The readouts are painted by the editor, so repaint as the cap moves
        // rather than trailing it by a timer tick.
        fader.onValueChange = [this] { repaint(); };
        addAndMakeVisible (fader);
        attachments.faders[i] = std::make_unique<SliderAttachment> (state, spec.id, fader);
    }

    // --- CHARACTER keys ----------------------------------------------------------
    for (size_t i = 0; i < characterKeys.size(); ++i)
    {
        auto& key = characterKeys[i];
        key.setButtonText (SaturatorCurves::characterNames[i]);
        key.setComponentID (juce::String ("character") + SaturatorCurves::characterNames[i]);
        key.setTooltip (kCharacterTips[i]);
        key.setPaintingIsUnclipped (true);   // the lit lamp's glow
        key.onClick = [this, i] { chooseCharacter ((int) i); };
        addAndMakeVisible (key);
    }
    showCharacter();

    // --- AUTO GAIN key, in the header ----------------------------------------------
    autoGainKey.setButtonText ("AUTO GAIN");
    autoGainKey.setComponentID (ParamID::autoGain);
    autoGainKey.setClickingTogglesState (true);
    autoGainKey.setPaintingIsUnclipped (true);
    autoGainKey.setTooltip ("Lit: the level drops as DRIVE rises, so you hear the colour rather than the loudness.");
    addAndMakeVisible (autoGainKey);
    attachments.autoGain = std::make_unique<ButtonAttachment> (state, ParamID::autoGain, autoGainKey);

    // --- Meters, preset window and theme switch -------------------------------------
    addAndMakeVisible (levels);
    addAndMakeVisible (transfer);
    addAndMakeVisible (face.presets);

    // The theme switch: Auto (the computer's setting), Light or Dark, shared by
    // every Zanders plug-in. Another one may have changed it since we last looked.
    face.themeSwitch.setComponentID ("theme");
    addAndMakeVisible (face.themeSwitch);
    Zanders::ThemeManager::get().reloadSavedMode();
    Zanders::ThemeManager::get().addListener (this);

    setResizable (true, true);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio ((double) designWidth / (double) designHeight);
    setResizeLimits ((int) designWidth, (int) designHeight, (int) (designWidth * 2.0f), (int) (designHeight * 2.0f));

    setSize ((int) designWidth, (int) designHeight);
    shown.lastTick = juce::Time::getMillisecondCounterHiRes() * 0.001;
    startTimerHz (30);
}

SaturatorAudioProcessorEditor::~SaturatorAudioProcessorEditor()
{
    stopTimer();
    if (auto* themes = Zanders::ThemeManager::getInstanceWithoutCreating())
        themes->removeListener (this);
    setLookAndFeel (nullptr);
}

void SaturatorAudioProcessorEditor::themeChanged()
{
    look.applyTheme();
    sendLookAndFeelChange();   // children re-read their colours, and everything repaints
}

void SaturatorAudioProcessorEditor::chooseCharacter (int index)
{
    auto* parameter = processorRef.getState().getParameter (ParamID::character);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 ((float) index));
    parameter->endChangeGesture();
    showCharacter();
}

void SaturatorAudioProcessorEditor::showCharacter()
{
    const int index = juce::jlimit (0, SaturatorCurves::numCharacters - 1,
                                    juce::roundToInt (paramValue (processorRef, ParamID::character)));
    if (index == shown.character)
        return;

    shown.character = index;
    for (size_t i = 0; i < characterKeys.size(); ++i)
        characterKeys[i].setToggleState ((int) i == index, juce::dontSendNotification);
    repaint();   // the lamps' glow reaches past the keys
}

void SaturatorAudioProcessorEditor::timerCallback()
{
    using M = SaturatorVisualModel;

    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto seconds = (float) juce::jlimit (0.0, 0.5, now - shown.lastTick);
    shown.lastTick = now;

    const auto meters = processorRef.takeMeters();
    shown.input  = M::fall (shown.input,  meters.input,  seconds);
    shown.output = M::fall (shown.output, meters.output, seconds);
    shown.heat   = M::fall (shown.heat,   meters.heat,   seconds);
    levels.setLevels (shown.input, shown.heat, shown.output);
    transfer.setInputLevel (shown.input);
    transfer.refresh();

    showCharacter();
    face.presets.refresh();
}

void SaturatorAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const float s = uiScale;
    const auto w = (float) getWidth();

    // The faceplate (cached): brushed metal, screws, outline. Behind its round
    // corners, the plate's edge colour rather than whatever the host paints.
    g.fillAll (t.plate.edge);
    face.plate.draw (g, getLocalBounds(), t, s);

    paintHeader (g, s);

    // An engraved divider before the faders.
    Zanders::Draw::engravedLineH (g, kPanelPad * s, w - kPanelPad * s, (float) layout.dividerY, t, s);

    paintFaderLabels (g, s);
}

void SaturatorAudioProcessorEditor::paintHeader (juce::Graphics& g, float s) const
{
    const auto& t = Zanders::theme();
    const auto area = layout.header.toFloat();

    // The wordmark: ZANDERS, then the plug-in's name in the brand red.
    const auto font = wordmarkFont (s);
    g.setFont (font);
    const juce::String house (kWordmarkHouse);
    Zanders::Draw::engravedText (g, house, area, juce::Justification::centredLeft, t.ink.strong, t, s);
    Zanders::Draw::engravedText (g, kWordmarkName, area.withTrimmedLeft (Zanders::Fonts::width (font, house)),
                                 juce::Justification::centredLeft, t.ink.brand, t, s);

    // The preset window, the AUTO GAIN key and the theme switch under it are children.
}

void SaturatorAudioProcessorEditor::paintFaderLabels (juce::Graphics& g, float s) const
{
    const auto& t = Zanders::theme();
    const auto nameFont  = Fonts::sans (11.0f * s, true, 0.16f);   // legend-section
    const auto valueFont = Fonts::mono (10.0f * s);                // readout

    const std::array<juce::String, 4> values
    {
        Format::decibels (SaturatorCurves::toneDb (paramValue (processorRef, ParamID::tone))),
        Format::percent (paramValue (processorRef, ParamID::bias)),
        Format::percent (paramValue (processorRef, ParamID::mix)),
        Format::decibels (paramValue (processorRef, ParamID::output)),
    };

    for (size_t i = 0; i < kFaders.size(); ++i)
    {
        const auto r = layout.faderLabels[i].toFloat();
        g.setFont (nameFont);
        Zanders::Draw::engravedText (g, kFaders[i].name, r, juce::Justification::centredLeft, t.ink.regular, t, s);
        g.setFont (valueFont);
        Zanders::Draw::engravedText (g, values[i], r, juce::Justification::centredRight, t.ink.muted, t, s);
    }
}

void SaturatorAudioProcessorEditor::resized()
{
    uiScale = (float) getWidth() / designWidth;
    const float s = uiScale;
    const auto px = [s] (float v) { return (int) std::round (v * s); };

    look.setUiScale (s);
    levels.setUiScale (s);
    transfer.setUiScale (s);

    auto area = getLocalBounds().reduced (px (kPanelPad));

    // Header: the wordmark, the preset window, the AUTO GAIN key; the theme
    // switch centred under AUTO GAIN, beside the DRIVE knob (it doesn't push
    // the knob down).
    layout.header = area.removeFromTop (px (20.0f));
    {
        auto header = layout.header;
        const auto key = header.removeFromRight (px (96.0f));
        autoGainKey.setBounds (key);
        autoGainKey.setButtonText (SaturatorLookAndFeel::fitKeyLabel ("AUTO GAIN", false, (float) key.getWidth(),
                                                                       SaturatorLookAndFeel::keyScale (false, (float) key.getHeight())));
        face.themeSwitch.setBounds (juce::Rectangle<int> (px (41.0f), px (16.0f))
                                        .withCentre ({ key.getCentreX(), key.getBottom() + px (16.0f) }));
        header.removeFromRight (px (8.0f));

        const auto wordmark = (int) std::ceil (Zanders::Fonts::width (wordmarkFont (s), juce::String (kWordmarkHouse) + kWordmarkName));
        header.removeFromLeft (wordmark + px (10.0f));
        face.presets.setBounds (header.withSizeKeepingCentre (header.getWidth(), px (18.0f)));
    }

    // The knob's scale reaches just above its square and its readout ends a
    // little inside it: these gaps put about as much plate above the drawing
    // as below it, down to the LED strip.
    area.removeFromTop (px (18.0f));
    driveSlider.setBounds (area.removeFromTop (px (172.0f)).withSizeKeepingCentre (px (172.0f), px (172.0f)));

    area.removeFromTop (px (12.0f));
    levels.setBounds (area.removeFromTop (px (40.0f)));

    // A row of four CHARACTER keys, space-8 apart.
    area.removeFromTop (px (8.0f));
    {
        auto row = area.removeFromTop (px (18.0f));
        const int gap  = px (8.0f);
        const int keyW = (row.getWidth() - gap * (int) (characterKeys.size() - 1)) / (int) characterKeys.size();
        for (size_t i = 0; i < characterKeys.size(); ++i)
        {
            characterKeys[i].setBounds (i + 1 < characterKeys.size() ? row.removeFromLeft (keyW) : row);
            row.removeFromLeft (gap);
        }
    }

    area.removeFromTop (px (6.0f));
    transfer.setBounds (area.removeFromTop (px (114.0f)));

    area.removeFromTop (px (20.0f));
    layout.dividerY = area.getY();
    area.removeFromTop (px (18.0f));   // padding under the divider

    // Two rows of two faders, space-22 apart: TONE and BIAS, then MIX and OUTPUT.
    const int gap = px (22.0f);
    for (size_t row = 0; row < 2; ++row)
    {
        if (row > 0)
            area.removeFromTop (px (12.0f));
        auto faderRow = area.removeFromTop (px (40.0f));
        const int colW = (faderRow.getWidth() - gap) / 2;
        for (size_t col = 0; col < 2; ++col)
        {
            const size_t index = row * 2 + col;
            auto column = col == 0 ? faderRow.removeFromLeft (colW) : faderRow.withTrimmedLeft (gap);
            layout.faderLabels[index] = column.removeFromTop (px (14.0f));
            column.removeFromTop (px (6.0f));
            faders[index].setBounds (column.removeFromTop (px (20.0f)));
        }
    }
}
