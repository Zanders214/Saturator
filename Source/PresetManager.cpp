#include "PresetManager.h"

#include <algorithm>

#include "PluginProcessor.h"

const juce::Identifier PresetManager::presetTag { "SATURATOR_PRESET" };

namespace
{
const juce::Identifier parameterTag  { "PARAM" };
const juce::Identifier currentNameId { "presetName" };   // on the processor's state, saved with the project
constexpr int formatVersion = 1;
}

PresetManager::PresetManager (SaturatorAudioProcessor& p) : processor (p)
{
}

juce::File PresetManager::defaultFolder()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory)
               .getChildFile ("Library/Audio/Presets/Zanders/Saturator");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("Zanders/Saturator/Presets");
   #endif
}

juce::Array<juce::File> PresetManager::getPresets() const
{
    auto files = presetFolder.findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileExtension);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0;
    });
    return files;
}

juce::String PresetManager::getCurrentName() const
{
    return processor.getState().state.getProperty (currentNameId).toString();
}

void PresetManager::setCurrentName (const juce::String& name)
{
    processor.getState().state.setProperty (currentNameId, name, nullptr);
}

juce::ValueTree PresetManager::capture() const
{
    juce::ValueTree preset (presetTag);
    preset.setProperty ("version", formatVersion, nullptr);

    for (const auto* p : processor.getParameters())
        if (const auto* withId = dynamic_cast<const juce::RangedAudioParameter*> (p))
        {
            juce::ValueTree value (parameterTag);
            value.setProperty ("id", withId->getParameterID(), nullptr);
            value.setProperty ("value", withId->convertFrom0to1 (withId->getValue()), nullptr);
            preset.appendChild (value, nullptr);
        }

    return preset;
}

bool PresetManager::apply (const juce::ValueTree& preset)
{
    if (! preset.hasType (presetTag))
        return false;

    for (auto* p : processor.getParameters())
    {
        auto* withId = dynamic_cast<juce::RangedAudioParameter*> (p);
        if (withId == nullptr)
            continue;

        const auto saved = preset.getChildWithProperty ("id", withId->getParameterID());
        const float normalised = saved.isValid() ? withId->convertTo0to1 ((float) saved.getProperty ("value"))
                                                 : withId->getDefaultValue();
        withId->beginChangeGesture();
        withId->setValueNotifyingHost (normalised);
        withId->endChangeGesture();
    }

    return true;
}

juce::File PresetManager::fileFor (const juce::String& name) const
{
    return presetFolder.getChildFile (juce::File::createLegalFileName (name.trim()) + fileExtension);
}

juce::String PresetManager::save (const juce::String& name)
{
    const auto legal = juce::File::createLegalFileName (name.trim());
    if (legal.isEmpty())
        return "Give the preset a name.";
    if (const auto made = presetFolder.createDirectory(); made.failed())
        return "Couldn't make the presets folder: " + made.getErrorMessage();

    if (const auto error = write (capture(), fileFor (legal)); error.isNotEmpty())
        return error;
    setCurrentName (legal);
    return {};
}

bool PresetManager::currentIsSaved() const
{
    const auto name = getCurrentName();
    return name.isNotEmpty() && fileFor (name).existsAsFile();
}

juce::String PresetManager::update()
{
    if (! currentIsSaved())
        return "There's no saved preset to update.";
    return save (getCurrentName());
}

juce::String PresetManager::remove (const juce::String& name)
{
    const auto file = fileFor (name);
    if (name.trim().isEmpty() || ! file.existsAsFile())
        return "There's no preset called " + name.trim() + ".";
    if (! file.deleteFile())
        return "Couldn't delete " + file.getFullPathName() + ".";
    if (getCurrentName() == file.getFileNameWithoutExtension())
        setCurrentName ({});
    return {};
}

juce::String PresetManager::exportTo (const juce::File& file) const
{
    return write (capture(), file.withFileExtension (fileExtension));
}

juce::String PresetManager::load (const juce::File& file)
{
    if (! apply (read (file)))
        return file.getFileName() + " isn't a Saturator preset.";
    setCurrentName (file.getFileNameWithoutExtension());
    return {};
}

void PresetManager::loadInit()
{
    apply (juce::ValueTree (presetTag));   // mentions nothing, so all of it returns to its default
    setCurrentName ({});
}

juce::String PresetManager::importFrom (const juce::File& file)
{
    const auto preset = read (file);
    if (! preset.hasType (presetTag))
        return file.getFileName() + " isn't a Saturator preset.";

    // Keep a copy beside the others, under its own name (numbered if another
    // preset has it); the same file imported again isn't copied twice.
    auto kept = file;
    if (file.getParentDirectory() != presetFolder)
    {
        if (const auto made = presetFolder.createDirectory(); made.failed())
            return "Couldn't make the presets folder: " + made.getErrorMessage();
        const auto name = file.getFileNameWithoutExtension();
        kept = fileFor (name);
        int number = 1;
        while (kept.existsAsFile() && ! kept.hasIdenticalContentTo (file))
            kept = fileFor (name + " (" + juce::String (++number) + ")");
        if (! kept.existsAsFile() && ! file.copyFileTo (kept))
            return "Couldn't copy " + file.getFileName() + " into the presets folder.";
    }

    apply (preset);
    setCurrentName (kept.getFileNameWithoutExtension());
    return {};
}

// --- Factory presets -------------------------------------------------------------
// Each lists only what differs from the defaults (TAPE, DRIVE 25% (+9 dB), no
// BIAS, TONE flat, MIX 100%, OUTPUT 0 dB, AUTO GAIN on). CHARACTER is its index:
// 0 TAPE, 1 TUBE, 2 CLIP, 3 FOLD.

const std::vector<PresetManager::Factory>& PresetManager::factoryPresets()
{
    static const std::vector<Factory> presets {
        { "Warm Tape",      { { "drive", 0.35f }, { "bias", 0.15f }, { "tone", -0.25f } } },
        { "Gentle Glue",    { { "drive", 0.15f }, { "tone", -0.1f } } },
        { "Tube Glow",      { { "character", 1.0f }, { "drive", 0.4f }, { "bias", 0.2f }, { "tone", 0.15f } } },
        { "Bass Grit",      { { "character", 1.0f }, { "drive", 0.6f }, { "bias", 0.45f }, { "tone", -0.35f }, { "mix", 0.75f } } },
        { "Drum Crush",     { { "character", 2.0f }, { "drive", 0.7f }, { "tone", 0.25f }, { "mix", 0.6f } } },
        { "Parallel Smash", { { "character", 2.0f }, { "drive", 0.95f }, { "mix", 0.3f }, { "output", -1.0f } } },
        { "Fold Lead",      { { "character", 3.0f }, { "drive", 0.45f }, { "tone", 0.2f }, { "mix", 0.7f } } },
        { "Lo-Fi Crunch",   { { "character", 3.0f }, { "drive", 0.8f }, { "bias", 0.3f }, { "tone", -0.6f }, { "mix", 0.5f } } },
    };
    return presets;
}

juce::ValueTree PresetManager::makePreset (const Factory& factory)
{
    juce::ValueTree preset (presetTag);
    preset.setProperty ("version", formatVersion, nullptr);
    for (const auto& [id, value] : factory.values)
    {
        juce::ValueTree parameter (parameterTag);
        parameter.setProperty ("id", juce::String (id), nullptr);
        parameter.setProperty ("value", value, nullptr);
        preset.appendChild (parameter, nullptr);
    }
    return preset;
}

int PresetManager::installFactoryPresets() const
{
    // A marker in the folder records that they've been written.
    const auto marker = presetFolder.getChildFile (".factory-presets-1");
    if (marker.existsAsFile() || presetFolder.createDirectory().failed())
        return 0;

    int written = 0;
    for (const auto& factory : factoryPresets())
        if (const auto file = fileFor (factory.name); ! file.existsAsFile() && write (makePreset (factory), file).isEmpty())
            ++written;
    marker.create();
    return written;
}

juce::String PresetManager::write (const juce::ValueTree& preset, const juce::File& file)
{
    if (const auto xml = preset.createXml(); xml == nullptr || ! xml->writeTo (file))
        return "Couldn't write " + file.getFullPathName() + ".";
    return {};
}

juce::ValueTree PresetManager::read (const juce::File& file)
{
    if (const auto xml = juce::XmlDocument::parse (file))
        return juce::ValueTree::fromXml (*xml);
    return {};
}
