#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ParamIDs.h"

namespace
{
    const std::atomic<float>* find (const juce::AudioProcessorValueTreeState& state, const char* id)
    {
        auto* value = state.getRawParameterValue (id);
        jassert (value != nullptr);   // every ID here is in the layout
        return value;
    }
}

SaturatorAudioProcessor::Raw::Raw (const juce::AudioProcessorValueTreeState& state)
    : drive     (find (state, ParamID::drive)),
      character (find (state, ParamID::character)),
      bias      (find (state, ParamID::bias)),
      tone      (find (state, ParamID::tone)),
      mix       (find (state, ParamID::mix)),
      output    (find (state, ParamID::output)),
      autoGain  (find (state, ParamID::autoGain))
{
}

SaturatorAudioProcessor::SaturatorAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout SaturatorAudioProcessor::createParameterLayout()
{
    using namespace juce;

    AudioProcessorValueTreeState::ParameterLayout layout;

    const auto percentFromValue = [] (float value, int) { return String (roundToInt (value * 100.0f)) + " %"; };

    // DRIVE: 0..100% is 0 to +36 dB into the curve.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::drive, 1 }, "Drive",
        NormalisableRange<float> (0.0f, 1.0f), 0.25f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
        {
            return String (roundToInt (value * 100.0f)) + " % (+" + String (SaturatorCurves::driveDb (value), 1) + " dB)";
        })));

    StringArray characters;
    for (const auto* name : SaturatorCurves::characterNames)
        characters.add (String (name).substring (0, 1) + String (name).substring (1).toLowerCase());
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamID::character, 1 }, "Character", characters, 0));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::bias, 1 }, "Bias",
        NormalisableRange<float> (0.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percentFromValue)));

    // TONE: -1..1 tilts the treble by -6..+6 dB around 800 Hz.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::tone, 1 }, "Tone",
        NormalisableRange<float> (-1.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float value, int)
        {
            return String (SaturatorCurves::toneDb (value), 1) + " dB";
        })));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::mix, 1 }, "Mix",
        NormalisableRange<float> (0.0f, 1.0f), 1.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction (percentFromValue)));

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::output, 1 }, "Output",
        NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB")));

    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamID::autoGain, 1 }, "Auto Gain", true));

    return layout;
}

void SaturatorAudioProcessor::pushControls() noexcept
{
    engine.setDrive     (raw.drive->load());
    engine.setCharacter (SaturatorCurves::characterFromIndex (juce::roundToInt (raw.character->load())));
    engine.setBias      (raw.bias->load());
    engine.setTone      (raw.tone->load());
    engine.setMix       (raw.mix->load());
    engine.setOutputDb  (raw.output->load());
    engine.setAutoGain  (raw.autoGain->load() >= 0.5f);
}

void SaturatorAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    pushControls();   // so the engine starts at the current settings, not ramping to them
    engine.prepare (sampleRate, juce::jmax (getTotalNumInputChannels(), getTotalNumOutputChannels()), samplesPerBlock);
    setLatencySamples (engine.getLatencySamples());
}

void SaturatorAudioProcessor::releaseResources()
{
    // Nothing to free: the engine's buffers are sized once in prepareToPlay()
    // and reused, so there is no per-session allocation to release here.
}

bool SaturatorAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOutput = layouts.getMainOutputChannelSet();
    const auto& mainInput  = layouts.getMainInputChannelSet();

    if (mainOutput != juce::AudioChannelSet::mono()
        && mainOutput != juce::AudioChannelSet::stereo())
        return false;

    return mainInput == mainOutput;
}

void SaturatorAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();

    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    pushControls();
    engine.process (buffer);
}

juce::AudioProcessorEditor* SaturatorAudioProcessor::createEditor()
{
    return new SaturatorAudioProcessorEditor (*this);   // NOSONAR(cpp:S5025): JUCE's API hands ownership of a raw pointer to the host wrapper
}

bool SaturatorAudioProcessor::hasEditor() const            { return true; }

const juce::String SaturatorAudioProcessor::getName() const { return JucePlugin_Name; }   // NOSONAR(cpp:S5951): signature fixed by juce::AudioProcessor

bool SaturatorAudioProcessor::acceptsMidi() const          { return false; }
bool SaturatorAudioProcessor::producesMidi() const         { return false; }
bool SaturatorAudioProcessor::isMidiEffect() const         { return false; }
// The DC blocker and the oversampling filters ring for a few milliseconds at most.
double SaturatorAudioProcessor::getTailLengthSeconds() const { return 0.0; }

int SaturatorAudioProcessor::getNumPrograms()              { return 1; }
int SaturatorAudioProcessor::getCurrentProgram()           { return 0; }
// A single unnamed program: presets are files (PresetManager), not host programs.
void SaturatorAudioProcessor::setCurrentProgram (int)      { /* only program 0 exists */ }
const juce::String SaturatorAudioProcessor::getProgramName (int) { return {}; }   // NOSONAR(cpp:S5951): signature fixed by juce::AudioProcessor
void SaturatorAudioProcessor::changeProgramName (int, const juce::String&) { /* the one program has no name */ }

void SaturatorAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto xml = apvts.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void SaturatorAudioProcessor::setStateInformation (const void* data, int sizeInBytes)   // NOSONAR(cpp:S5008): signature fixed by juce::AudioProcessor
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SaturatorAudioProcessor();   // NOSONAR(cpp:S5025): JUCE's plug-in entry point hands over a raw pointer
}
