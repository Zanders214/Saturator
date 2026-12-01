/*
    Saturator plugin tests.

    Drives the real SaturatorAudioProcessor and its editor headlessly: parameter
    layout, bus support, latency, audio, state save/restore, presets, and
    offscreen renders of the whole editor (both themes, two sizes) so every
    paint / layout path runs exactly as it does in a host. The DSP maths has its
    own tests in SaturatorEngineTests.cpp; this file covers the host-facing
    wrapper and the UI.

    Same plain check() + int main() shape as the other tests, so it plugs into
    CTest without a framework. On Linux CTest runs it under xvfb-run.
*/

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ParamIDs.h"

#include <cmath>
#include <cstdio>
#include <memory>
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

float param (const SaturatorAudioProcessor& p, const char* id)
{
    return p.getState().getRawParameterValue (id)->load();
}

void setParam (SaturatorAudioProcessor& p, const char* id, float value)
{
    auto* prm = p.getState().getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (value));
}

// Paints a component (and its visible children) into an offscreen software
// image, so the render is identical on every platform and needs no window.
juce::Image render (juce::Component& c)
{
    juce::Image image (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g (image);
    c.paintEntireComponent (g, true);
    return image;
}

// True when a render drew real content rather than a flat fill.
bool hasDetail (const juce::Image& image)
{
    const auto reference = image.getPixelAt (0, 0);
    int differing = 0;
    for (int y = 0; y < image.getHeight(); y += 4)
        for (int x = 0; x < image.getWidth(); x += 4)
            if (image.getPixelAt (x, y) != reference)
                ++differing;
    return differing > 100;
}

// How many sampled pixels differ between two same-sized renders.
int pixelsChanged (const juce::Image& a, const juce::Image& b)
{
    int changed = 0;
    for (int y = 0; y < a.getHeight(); y += 2)
        for (int x = 0; x < a.getWidth(); x += 2)
            if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                ++changed;
    return changed;
}

void pumpMessages (int milliseconds)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (milliseconds);
}

// Pumps the message loop until `done` holds or ~2 s pass; true if it held.
template <typename Condition>
bool pumpUntil (Condition done)
{
    for (int i = 0; i < 100 && ! done(); ++i)
        pumpMessages (20);
    return done();
}

juce::Component* findById (juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
        if (child->getComponentID() == id)
            return child;
    return nullptr;
}

template <typename ComponentType>
ComponentType* findChild (juce::Component& parent)
{
    for (auto* child : parent.getChildren())
        if (auto* match = dynamic_cast<ComponentType*> (child))
            return match;
    return nullptr;
}

/** Runs a sine through the processor's real callback; returns the last block's RMS. */
float runSine (SaturatorAudioProcessor& p, float amplitude, int blocks, int block = 512)
{
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> buffer (2, block);
    for (int b = 0; b < blocks; ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int n = 0; n < block; ++n)
                buffer.setSample (ch, n, amplitude * std::sin (0.0654f * (float) (b * block + n)));
        p.processBlock (buffer, midi);
    }
    return buffer.getRMSLevel (0, 0, block);
}

// ---- Processor --------------------------------------------------------------
void testProcessorBasics()
{
    std::printf ("Processor basics:\n");
    SaturatorAudioProcessor p;

    check (p.getName() == "ZandersSaturator", "the plug-in is called ZandersSaturator");
    check (! p.acceptsMidi() && ! p.producesMidi() && ! p.isMidiEffect(), "an audio effect: no MIDI in or out");
    check (p.hasEditor(), "it has an editor");
    check (p.getTailLengthSeconds() == 0.0, "no tail");
    check (p.getNumPrograms() == 1 && p.getCurrentProgram() == 0 && p.getProgramName (0).isEmpty(),
           "one unnamed program (presets are files)");
    p.setCurrentProgram (0);
    p.changeProgramName (0, "ignored");

    check (approx (param (p, ParamID::drive), 0.25f, 1.0e-6f), "DRIVE starts at 25%");
    check (juce::exactlyEqual (param (p, ParamID::character), 0.0f), "CHARACTER starts at TAPE");
    check (juce::exactlyEqual (param (p, ParamID::bias), 0.0f) && juce::exactlyEqual (param (p, ParamID::tone), 0.0f), "no BIAS, TONE flat");
    check (approx (param (p, ParamID::mix), 1.0f, 1.0e-6f) && approx (param (p, ParamID::output), 0.0f, 1.0e-4f), "MIX 100%, OUTPUT 0 dB");
    check (param (p, ParamID::autoGain) >= 0.5f, "AUTO GAIN on");

    auto* drive = p.getState().getParameter (ParamID::drive);
    check (drive->getText (1.0f, 64).contains ("+36.0 dB"), "DRIVE shows its gain in dB to the host");
    auto* tone = p.getState().getParameter (ParamID::tone);
    check (tone->getText (0.0f, 64) == "-6.0 dB", "TONE shows its tilt in dB");
    auto* character = p.getState().getParameter (ParamID::character);
    check (character->getText (1.0f, 64) == "Fold", "CHARACTER names its choices (Tape .. Fold)");

    p.prepareToPlay (48000.0, 512);
    check (p.getLatencySamples() > 0, "it reports the oversampling's latency (" + std::to_string (p.getLatencySamples()) + " samples)");
    p.releaseResources();
}

void testBusLayouts()
{
    std::printf ("Bus layouts:\n");
    SaturatorAudioProcessor p;
    juce::AudioProcessor::BusesLayout layout;

    layout.inputBuses.add (juce::AudioChannelSet::stereo());
    layout.outputBuses.add (juce::AudioChannelSet::stereo());
    check (p.checkBusesLayoutSupported (layout), "stereo in, stereo out");

    layout.inputBuses.getReference (0)  = juce::AudioChannelSet::mono();
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    check (p.checkBusesLayoutSupported (layout), "mono in, mono out");

    layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
    check (! p.checkBusesLayoutSupported (layout), "not mono in, stereo out");

    layout.inputBuses.getReference (0)  = juce::AudioChannelSet::create5point1();
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::create5point1();
    check (! p.checkBusesLayoutSupported (layout), "not surround");
}

void testProcessing()
{
    std::printf ("Processing:\n");
    SaturatorAudioProcessor p;
    p.prepareToPlay (48000.0, 512);

    // AUTO GAIN off, so DRIVE's loudness shows.
    setParam (p, ParamID::autoGain, 0.0f);
    setParam (p, ParamID::drive, 0.0f);
    const float clean = runSine (p, 0.1f, 40);
    check (approx (clean, 0.1f / std::sqrt (2.0f), 0.005f), "no DRIVE on a quiet sine: about the level it went in");

    setParam (p, ParamID::drive, 1.0f);
    const float driven = runSine (p, 0.1f, 40);
    check (driven > 4.0f * clean, "full DRIVE without AUTO GAIN is much louder");

    setParam (p, ParamID::autoGain, 1.0f);
    const float matched = runSine (p, 0.25f, 40);
    check (approx (SaturatorCurves::gainToDb (matched / (0.25f / std::sqrt (2.0f))), 0.0f, 3.0f),
           "with AUTO GAIN a -12 dBFS sine comes out within 3 dB of its level");

    setParam (p, ParamID::output, -12.0f);
    const float quieter = runSine (p, 0.25f, 40);
    check (approx (SaturatorCurves::gainToDb (quieter / matched), -12.0f, 0.3f), "OUTPUT -12 dB is 12 dB quieter");

    const auto meters = p.takeMeters();
    check (meters.input > 0.2f && meters.output > 0.0f && meters.heat > 0.5f, "the meters follow the audio");

    // From a fresh start (no filter still ringing), silence stays silent,
    // whatever the BIAS: the curve takes its own shift back out.
    setParam (p, ParamID::bias, 1.0f);
    p.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> silence (2, 512);
    silence.clear();
    juce::MidiBuffer midi;
    p.processBlock (silence, midi);
    check (silence.getMagnitude (0, 512) < 1.0e-6f, "silence in, silence out, even with full BIAS");
}

void testStateRoundTrip()
{
    std::printf ("State:\n");
    SaturatorAudioProcessor a;
    setParam (a, ParamID::drive, 0.8f);
    setParam (a, ParamID::character, 2.0f);
    setParam (a, ParamID::bias, 0.4f);
    setParam (a, ParamID::tone, -0.5f);
    setParam (a, ParamID::mix, 0.3f);
    setParam (a, ParamID::output, -3.0f);
    setParam (a, ParamID::autoGain, 0.0f);

    juce::MemoryBlock saved;
    a.getStateInformation (saved);

    SaturatorAudioProcessor b;
    b.setStateInformation (saved.getData(), (int) saved.getSize());
    check (approx (param (b, ParamID::drive), 0.8f, 1.0e-4f) && juce::exactlyEqual (param (b, ParamID::character), 2.0f)
             && approx (param (b, ParamID::bias), 0.4f, 1.0e-4f) && approx (param (b, ParamID::tone), -0.5f, 1.0e-4f)
             && approx (param (b, ParamID::mix), 0.3f, 1.0e-4f) && approx (param (b, ParamID::output), -3.0f, 0.05f)
             && param (b, ParamID::autoGain) < 0.5f,
           "every setting comes back with the project");

    const char junk[] = "not a saturator state";
    b.setStateInformation (junk, (int) sizeof (junk));
    check (approx (param (b, ParamID::drive), 0.8f, 1.0e-4f), "a state that isn't Saturator's is ignored");
}

// ---- Editor -------------------------------------------------------------------
void testEditor()
{
    std::printf ("Editor:\n");
    SaturatorAudioProcessor p;
    p.prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());

    check (editor->getWidth() == 360 && editor->getHeight() == 590, "the face is 360 x 590 at 1x");
    check (editor->isResizable(), "and resizable");

    for (const auto mode : { Zanders::ThemeMode::light, Zanders::ThemeMode::dark })
    {
        Zanders::ThemeManager::get().setMode (mode);
        const auto name = std::string (mode == Zanders::ThemeMode::light ? "light" : "dark");
        check (hasDetail (render (*editor)), "the " + name + " face renders at 1x");
        editor->setSize (720, 1180);
        check (hasDetail (render (*editor)), "the " + name + " face renders at 2x");
        editor->setSize (360, 590);
    }
    const auto dark = render (*editor);
    Zanders::ThemeManager::get().setMode (Zanders::ThemeMode::light);
    check (pixelsChanged (dark, render (*editor)) > 1000, "the theme switch changes the whole face");
    Zanders::ThemeManager::get().setMode (Zanders::ThemeMode::automatic);

    // Every control lies inside the face, clear of the 26 px padding.
    const auto inner = editor->getLocalBounds().reduced (26);
    bool inside = true;
    for (auto* child : editor->getChildren())
        if (child->isVisible() && dynamic_cast<juce::TooltipWindow*> (child) == nullptr
            && dynamic_cast<juce::ResizableCornerComponent*> (child) == nullptr)
            if (! inner.contains (child->getBounds()))
            {
                inside = false;
                std::printf ("    outside the padding: %s %s\n", child->getComponentID().toRawUTF8(),
                             child->getBounds().toString().toRawUTF8());
            }
    check (inside, "every control sits inside the faceplate's padding");

    // The CHARACTER keys: one lit, and a click picks another.
    auto* tube = dynamic_cast<juce::TextButton*> (findById (*editor, "characterTUBE"));
    auto* tape = dynamic_cast<juce::TextButton*> (findById (*editor, "characterTAPE"));
    check (tube != nullptr && tape != nullptr && tape->getToggleState() && ! tube->getToggleState(),
           "four CHARACTER keys, TAPE's lamp lit");
    if (tube != nullptr && tape != nullptr)
    {
        tube->triggerClick();
        pumpUntil ([&] { return tube->getToggleState(); });
        check (juce::exactlyEqual (param (p, ParamID::character), 1.0f) && tube->getToggleState() && ! tape->getToggleState(),
               "clicking TUBE picks it and moves the lamp");

        setParam (p, ParamID::character, 3.0f);
        auto* fold = dynamic_cast<juce::TextButton*> (findById (*editor, "characterFOLD"));
        check (pumpUntil ([&] { return fold != nullptr && fold->getToggleState(); }), "the lamp follows automation");
    }

    // AUTO GAIN is a toggle on its parameter.
    auto* autoGain = dynamic_cast<juce::TextButton*> (findById (*editor, ParamID::autoGain));
    check (autoGain != nullptr && autoGain->getToggleState(), "AUTO GAIN's key is lit while it's on");
    if (autoGain != nullptr)
    {
        autoGain->triggerClick();
        check (pumpUntil ([&] { return param (p, ParamID::autoGain) < 0.5f; }), "clicking it turns AUTO GAIN off");
        check (autoGain->getButtonText() == "AUTO GAIN", "its legend fits the key whole");
    }

    // The faders move their parameters.
    auto* tone = dynamic_cast<juce::Slider*> (findById (*editor, ParamID::tone));
    check (tone != nullptr, "there's a TONE fader");
    if (tone != nullptr)
    {
        tone->setValue (0.5, juce::sendNotificationSync);
        check (approx (param (p, ParamID::tone), 0.5f, 1.0e-4f), "moving TONE sets its parameter");
    }

    // The meters move with the audio.
    const auto before = render (*editor);
    setParam (p, ParamID::drive, 1.0f);
    runSine (p, 0.7f, 40);
    pumpMessages (200);
    check (pixelsChanged (before, render (*editor)) > 50, "the LED strip and the TRANSFER meter light up with the signal");

    // The theme switch is there, and so is the preset window.
    check (findById (*editor, "theme") != nullptr && findChild<PresetButton> (*editor) != nullptr,
           "the header has the theme switch and the preset window");
}

void testLevelStripAndMeter()
{
    std::printf ("Meters:\n");
    SaturatorAudioProcessor p;

    LevelStrip strip;
    strip.setSize (308, 40);
    const auto dark = render (strip);
    strip.setLevels (0.5f, 0.6f, 0.4f);
    check (pixelsChanged (dark, render (strip)) > 20, "the LEDs light with the levels");

    TransferMeter meter (p.getState());
    meter.setSize (308, 114);
    const auto idle = render (meter);
    meter.setInputLevel (0.5f);
    const auto lit = render (meter);
    check (pixelsChanged (idle, lit) > 50, "the TRANSFER meter lights up to the input");

    setParam (p, ParamID::drive, 1.0f);
    meter.refresh();
    check (pixelsChanged (lit, render (meter)) > 50, "and redraws the curve when DRIVE moves");
}

// ---- Presets -------------------------------------------------------------------
void testPresets()
{
    std::printf ("Presets:\n");
    const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("saturator-preset-tests");
    root.deleteRecursively();
    const auto folder = root.getChildFile ("Presets");

    SaturatorAudioProcessor p;
    auto& presets = p.getPresets();
    check (PresetManager::defaultFolder().getFullPathName().contains ("Saturator"), "presets have a home folder");
    presets.setFolder (folder);
    check (presets.getPresets().isEmpty() && presets.getCurrentName().isEmpty(), "there are none to start with");

    setParam (p, ParamID::drive, 0.7f);
    setParam (p, ParamID::character, 1.0f);
    setParam (p, ParamID::mix, 0.6f);

    check (presets.save ("  ").isNotEmpty(), "a preset needs a name");
    check (presets.save ("Hot Tube").isEmpty() && presets.fileFor ("Hot Tube").existsAsFile()
             && presets.getCurrentName() == "Hot Tube",
           "saving writes Hot Tube.saturator into the folder and names the sound");

    setParam (p, ParamID::drive, 0.1f);
    setParam (p, ParamID::character, 0.0f);
    setParam (p, ParamID::mix, 1.0f);
    check (presets.load (presets.fileFor ("Hot Tube")).isEmpty(), "it loads");
    check (approx (param (p, ParamID::drive), 0.7f, 1.0e-3f) && juce::exactlyEqual (param (p, ParamID::character), 1.0f)
             && approx (param (p, ParamID::mix), 0.6f, 1.0e-3f),
           "and brings the sound back");

    setParam (p, ParamID::bias, 0.5f);
    check (presets.currentIsSaved() && presets.update().isEmpty(), "UPDATE saves over the preset in use");

    const auto exported = root.getChildFile ("Shared");
    check (presets.exportTo (exported).isEmpty() && exported.withFileExtension (".saturator").existsAsFile(),
           "EXPORT writes a .saturator file anywhere");

    presets.loadInit();
    check (approx (param (p, ParamID::drive), 0.25f, 1.0e-3f) && presets.getCurrentName().isEmpty(), "Init goes back to the defaults");

    check (presets.importFrom (exported.withFileExtension (".saturator")).isEmpty()
             && approx (param (p, ParamID::bias), 0.5f, 1.0e-3f) && presets.fileFor ("Shared").existsAsFile(),
           "IMPORT loads it and keeps a copy in the folder");

    const auto bogus = root.getChildFile ("bogus.saturator");
    bogus.replaceWithText ("<NOPE/>");
    check (presets.load (bogus).isNotEmpty() && presets.importFrom (bogus).isNotEmpty(), "a file that isn't a preset is refused");

    check (presets.remove ("Hot Tube").isEmpty() && ! presets.fileFor ("Hot Tube").existsAsFile(), "DELETE removes it");
    check (presets.remove ("Nothing Here").isNotEmpty(), "deleting one that isn't there says so");
    check (! presets.currentIsSaved() || presets.getCurrentName() == "Shared", "the preset in use is still named correctly");

    // The name in use is saved with the project.
    presets.save ("Kept");
    juce::MemoryBlock state;
    p.getStateInformation (state);
    SaturatorAudioProcessor restored;
    restored.setStateInformation (state.getData(), (int) state.getSize());
    check (restored.getPresets().getCurrentName() == "Kept", "the project remembers which preset is in use");

    root.deleteRecursively();
}

void testFactoryPresets()
{
    std::printf ("Factory presets:\n");
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("saturator-factory-tests");
    folder.deleteRecursively();

    SaturatorAudioProcessor p;
    auto& presets = p.getPresets();
    presets.setFolder (folder);

    const auto& factory = PresetManager::factoryPresets();
    check (factory.size() >= 6, "Saturator comes with its own presets");

    bool known = true;
    for (const auto& preset : factory)
        for (const auto& [id, value] : preset.values)
            known = known && p.getState().getParameter (id) != nullptr
                    && approx (p.getState().getParameterRange (id).snapToLegalValue (value), value, 1.0e-4f);
    check (known, "every factory setting is a real parameter, within its range");

    check (presets.installFactoryPresets() == (int) factory.size(), "they're written into the folder the first time");
    check (presets.installFactoryPresets() == 0, "and only the first time");
    presets.fileFor (factory.front().name).deleteFile();
    check (presets.installFactoryPresets() == 0 && ! presets.fileFor (factory.front().name).existsAsFile(),
           "one that was deleted stays deleted");

    check (presets.load (presets.fileFor ("Drum Crush")).isEmpty() && juce::exactlyEqual (param (p, ParamID::character), 2.0f),
           "Drum Crush loads as CLIP");
    folder.deleteRecursively();
}

void testPresetWindow()
{
    std::printf ("Preset window:\n");
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("saturator-window-tests");
    folder.deleteRecursively();

    SaturatorAudioProcessor p;
    p.getPresets().setFolder (folder);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    auto* window = findChild<PresetButton> (*editor);
    check (window != nullptr && window->getLabel() == "PRESETS", "the preset window says PRESETS before one is in use");
    if (window == nullptr)
        return;

    window->step (1);
    check (p.getPresets().getCurrentName().isNotEmpty() && window->getLabel() != "PRESETS",
           "its arrow loads the first factory preset and shows its name");
    const auto first = p.getPresets().getCurrentName();
    window->step (1);
    window->step (-1);
    check (p.getPresets().getCurrentName() == first, "and steps back and forth through them");

    auto& panel = window->openPanel();
    check (panel.isVisible() && editor->getIndexOfChildComponent (&panel) >= 0, "the name opens the presets panel over the face");
    check (hasDetail (render (*editor)), "which renders");
    window->closePanel();
    check (window->getPanel() == nullptr, "and closes");

    auto& naming = window->startNaming();
    naming.field().setText ("Mine", true);
    window->finishNaming (1);
    check (p.getPresets().fileFor ("Mine").existsAsFile() && p.getPresets().getCurrentName() == "Mine",
           "SAVE AS asks for a name and saves");

    auto* deleting = window->startDeleting();
    check (deleting != nullptr && deleting->getMessage().contains ("Mine"), "DELETE asks first, naming it");
    window->finishDeleting (1);
    check (! p.getPresets().fileFor ("Mine").existsAsFile(), "and deletes it");

    editor.reset();
    folder.deleteRecursively();
}
// With SATURATOR_SNAPSHOT_DIR set, writes the face in both themes (driven, at
// 2x) as PNGs there, to look at the design without opening a host.
void writeSnapshots()
{
    const auto dir = juce::SystemStats::getEnvironmentVariable ("SATURATOR_SNAPSHOT_DIR", {});
    if (dir.isEmpty())
        return;

    SaturatorAudioProcessor p;
    p.prepareToPlay (48000.0, 512);
    setParam (p, ParamID::drive, 0.55f);
    setParam (p, ParamID::character, 1.0f);
    setParam (p, ParamID::tone, 0.2f);
    std::unique_ptr<juce::AudioProcessorEditor> editor (p.createEditor());
    editor->setSize (720, 1180);
    runSine (p, 0.3f, 20);
    pumpMessages (100);

    for (const auto mode : { Zanders::ThemeMode::light, Zanders::ThemeMode::dark })
    {
        Zanders::ThemeManager::get().setMode (mode);
        const auto file = juce::File (dir).getChildFile (mode == Zanders::ThemeMode::light ? "saturator-light.png" : "saturator-dark.png");
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (render (*editor), out);
    }
    Zanders::ThemeManager::get().setMode (Zanders::ThemeMode::automatic);
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juce;

    std::printf ("Saturator plugin tests\n======================\n");

    testProcessorBasics();
    testBusLayouts();
    testProcessing();
    testStateRoundTrip();
    testEditor();
    testLevelStripAndMeter();
    testPresets();
    testFactoryPresets();
    testPresetWindow();
    writeSnapshots();

    std::printf ("\n%s\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    return failures == 0 ? 0 : 1;
}
