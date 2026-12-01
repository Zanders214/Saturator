#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>
#include <memory>

#include "PluginProcessor.h"
#include "SaturatorLookAndFeel.h"
#include "SaturatorTheme.h"
#include "PresetPanel.h"

/**
    PresetPrompt: a small plate over the editor (drawn inside it rather than as
    a window of its own, which a plug-in's host could put behind itself), with
    a title, what the prompt shows (contentHeight() tall) and a CANCEL and a
    confirm key. Return confirms, Escape cancels.
*/
class PresetPrompt : public juce::Component
{
public:
    PresetPrompt (juce::String titleText, juce::String confirmText, float contentHeight, juce::LookAndFeel& pills)
        : title (std::move (titleText)), contentUnits (contentHeight)
    {
        for (auto* b : { &confirmButton, &cancelButton })
        {
            b->setLookAndFeel (&pills);
            SaturatorLookAndFeel::setCompactKey (*b);
            addAndMakeVisible (*b);
        }
        cancelButton.setButtonText ("CANCEL");
        cancelButton.onClick  = [this] { finish (0); };
        confirmButton.setButtonText (confirmText);
        confirmButton.onClick = [this] { finish (1); };
        setWantsKeyboardFocus (true);
    }

    ~PresetPrompt() override
    {
        for (auto* b : { &confirmButton, &cancelButton })
            b->setLookAndFeel (nullptr);
    }

    /** Called with 1 to confirm, 0 to cancel. */
    void setOnFinish (std::function<void (int)> callback) { onFinish = std::move (callback); }

    juce::TextButton& confirm() noexcept { return confirmButton; }

    virtual void focus()
    {
        if (isShowing())
            grabKeyboardFocus();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::returnKey)  { finish (1); return true; }
        if (key == juce::KeyPress::escapeKey)  { finish (0); return true; }
        return false;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace Saturator;
        const float s = scale();
        const auto& t = Zanders::theme();
        g.fillAll (juce::Colours::black.withAlpha (0.6f));

        // A small plate of its own, over the face.
        const auto r = panel.toFloat();
        juce::Path shape;
        shape.addRoundedRectangle (r, 4.0f * s);
        juce::DropShadow (juce::Colours::black.withAlpha (0.5f), juce::roundToInt (12.0f * s), { 0, juce::roundToInt (4.0f * s) })
            .drawForPath (g, shape);
        auto plate = juce::ColourGradient::vertical (t.plate.top, r.getY(), t.plate.bottom, r.getBottom());
        plate.addColour (0.55, t.plate.mid);
        g.setGradientFill (plate);
        g.fillPath (shape);
        g.setColour (t.plate.edge);
        g.strokePath (shape, juce::PathStrokeType (juce::jmax (1.0f, s)));

        g.setFont (Fonts::sans (11.0f * s, true, 0.16f));
        Zanders::Draw::engravedText (g, title, titleArea.toFloat(), juce::Justification::centredLeft, t.ink.regular, t, s);
        paintContent (g);
    }

    void resized() override
    {
        const float s = scale();
        panel = getLocalBounds().withSizeKeepingCentre (px (260.0f), px (78.0f + contentUnits));
        auto area = panel.reduced (px (14.0f), px (12.0f));
        titleArea = area.removeFromTop (px (14.0f));
        area.removeFromTop (px (8.0f));
        content = area.removeFromTop (px (contentUnits));
        area.removeFromTop (px (10.0f));
        auto row = area.removeFromTop (px (16.0f));
        confirmButton.setBounds (row.removeFromRight (px (84.0f)));
        row.removeFromRight (px (8.0f));
        cancelButton.setBounds (row.removeFromRight (px (84.0f)));
        layoutContent (s);
    }

    void parentSizeChanged() override
    {
        if (const auto* parent = getParentComponent())
            setBounds (parent->getLocalBounds());
    }

protected:
    /** Draws what the prompt shows into `content`. */
    virtual void paintContent (juce::Graphics&) {}
    /** Lays out what the prompt shows in `content`, at scale `s`. */
    virtual void layoutContent (float /*s*/) {}

    float scale() const noexcept { return (float) getWidth() / 360.0f; }
    int   px (float v) const     { return (int) std::round (v * scale()); }

    void finish (int result) const
    {
        if (result == 1 && ! confirmButton.isEnabled())
            return;
        if (onFinish != nullptr)
            onFinish (result);   // deletes this
    }

    juce::Rectangle<int> content;

private:
    const juce::String   title;
    const float          contentUnits;   // the content's height, at the editor's 360 px width
    juce::TextButton     confirmButton;
    juce::TextButton     cancelButton;
    juce::Rectangle<int> panel;
    juce::Rectangle<int> titleArea;
    std::function<void (int)> onFinish;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetPrompt)
};

/**
    PresetNamePrompt: asks for a preset's name. SAVE reads REPLACE when a
    preset of that name exists.
*/
class PresetNamePrompt final : public PresetPrompt
{
public:
    PresetNamePrompt (const PresetManager& p, const juce::String& name, juce::LookAndFeel& pills)
        : PresetPrompt ("SAVE PRESET", "SAVE", 26.0f, pills), presets (p)
    {
        nameField.setText (name, false);
        nameField.setSelectAllWhenFocused (true);
        // A black window; its colours come from the look-and-feel and follow the theme.
        nameField.onReturnKey = [this] { finish (1); };
        nameField.onEscapeKey = [this] { finish (0); };
        nameField.onTextChange = [this] { update(); };
        addAndMakeVisible (nameField);
        update();
    }

    juce::TextEditor& field() noexcept { return nameField; }
    juce::TextButton& save() noexcept  { return confirm(); }

    void focus() override
    {
        if (isShowing())
            nameField.grabKeyboardFocus();
    }

private:
    void layoutContent (float s) override
    {
        nameField.setFont (Saturator::Fonts::sans (13.0f * s, false, 0.0f));
        nameField.setBounds (content);
    }

    void update()
    {
        const auto name = nameField.getText().trim();
        confirm().setButtonText (name.isNotEmpty() && presets.fileFor (name).existsAsFile() ? "REPLACE" : "SAVE");
        confirm().setEnabled (juce::File::createLegalFileName (name).isNotEmpty());
    }

    const PresetManager& presets;
    juce::TextEditor     nameField;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetNamePrompt)
};

/** PresetDeletePrompt: asks before a preset is deleted, naming it. */
class PresetDeletePrompt final : public PresetPrompt
{
public:
    PresetDeletePrompt (const juce::String& presetName, juce::LookAndFeel& pills)
        : PresetPrompt ("DELETE PRESET", "DELETE", 32.0f, pills), name (presetName)
    {
    }

    const juce::String& getPresetName() const noexcept { return name; }

    /** The question asked. */
    juce::String getMessage() const { return "Delete \"" + name + "\" from your presets? This can't be undone."; }

private:
    void paintContent (juce::Graphics& g) override
    {
        g.setFont (Saturator::Fonts::sans (12.0f * scale(), false, 0.0f));
        g.setColour (Zanders::theme().ink.regular);
        g.drawFittedText (getMessage(), content, juce::Justification::centredLeft, 2, 1.0f);
    }

    const juce::String name;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetDeletePrompt)
};

/**
    PresetButton: the preset window in the header, beside the name. The
    name of the preset in use (PRESETS before there is one) sits between two
    arrows: they load the one before or after it in the folder, round from
    the last to the first; the name opens the presets panel (PresetPanel)
    over the editor. The panel's keys save (asking for a name), update,
    delete (asking first), import and export .saturator files (any, kept in the
    presets folder too) and show the folder.
*/
class PresetButton final : public juce::Component
{
public:
    PresetButton (SaturatorAudioProcessor& p, juce::LookAndFeel& pills) : presets (p.getPresets()), keys (pills)
    {
        setComponentID ("presets");
        setPaintingIsUnclipped (true);
        for (auto* b : { &previous, &next, &name })
            addAndMakeVisible (*b);
        previous.setTitle ("Previous preset");
        next.setTitle ("Next preset");
        previous.onClick = [this] { step (-1); };
        next.onClick     = [this] { step (1); };
        name.onClick     = [this] { openPanel(); };
        name.setTooltip ("Presets: save the sound (DRIVE, CHARACTER, BIAS, TONE, MIX, OUTPUT and AUTO GAIN), "
                         "load, update or delete one, or export and import .saturator files.");
        previous.setTooltip ("The previous preset");
        next.setTooltip ("The next preset");
        refresh();
    }

    ~PresetButton() override
    {
        prompt.reset();
        panel.reset();
    }

    /** The window cut into the plate, the arrows at its ends and the name between them. */
    void paint (juce::Graphics& g) override
    {
        const auto& t = Zanders::theme();
        const float k = (float) getHeight() / 18.0f;
        const auto r = getLocalBounds().toFloat().withTrimmedBottom (juce::jmax (1.0f, k));
        Zanders::Draw::recess (g, r, 3.0f * k, t.cut.window, t, k);

        if (name.isOver() || name.isDown())
        {
            g.setColour (juce::Colours::white.withAlpha (name.isDown() ? 0.08f : 0.05f));
            g.fillRect (name.getBounds().toFloat().withTrimmedBottom (juce::jmax (1.0f, k)));
        }
        for (auto* arrow : { &previous, &next })
        {
            const auto a = arrow->getBounds().toFloat().withTrimmedBottom (juce::jmax (1.0f, k));
            const bool left = arrow == &previous;
            if (arrow->isOver() || arrow->isDown())
            {
                g.setColour (juce::Colours::white.withAlpha (arrow->isDown() ? 0.08f : 0.05f));
                g.fillRoundedRectangle (a, 3.0f * k);
            }
            const auto c = a.getCentre();
            juce::Path chevron;
            const float d = left ? 1.0f : -1.0f;
            chevron.startNewSubPath (c.x + 2.0f * k * d, c.y - 4.0f * k);
            chevron.lineTo (c.x - 2.0f * k * d, c.y);
            chevron.lineTo (c.x + 2.0f * k * d, c.y + 4.0f * k);
            g.setColour (arrow->isOver() ? t.key.legend : t.cut.idle);
            g.strokePath (chevron, juce::PathStrokeType (1.5f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        g.setFont (windowFont ((float) getHeight()));
        g.setColour (t.key.legend);
        g.drawText (label, name.getBounds().toFloat(), juce::Justification::centred, false);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        const int arrowW = juce::roundToInt ((float) getHeight() * 1.05f);
        previous.setBounds (r.removeFromLeft (arrowW));
        next.setBounds (r.removeFromRight (arrowW));
        name.setBounds (r);
        fitLabel();
    }

    /** Follows the current preset's name. From the editor's timer. */
    void refresh()
    {
        const auto current = presets.getCurrentName();
        if (current == shownName)
            return;
        shownName = current;
        fitLabel();
        if (panel != nullptr)
            panel->reload();
    }

    /** The name shown (upper case, shortened to fit). */
    const juce::String& getLabel() const noexcept { return label; }

    juce::Button& previousArrow() noexcept { return previous; }
    juce::Button& nextArrow() noexcept     { return next; }
    juce::Button& nameKey() noexcept       { return name; }

    /** Loads the preset `delta` places from the one in use (round the ends);
        with none in use, the first going forward or the last going back. */
    void step (int delta)
    {
        presets.installFactoryPresets();   // the first time only
        const auto files = presets.getPresets();
        if (files.isEmpty())
            return;
        int index = -1;
        for (int i = 0; i < files.size(); ++i)
            if (files[i].getFileNameWithoutExtension() == presets.getCurrentName())
                index = i;
        const int count = files.size();
        const int to = index < 0 ? (delta > 0 ? 0 : count - 1) : ((index + delta) % count + count) % count;
        report (presets.load (files[to]), "Couldn't load that preset");
        refresh();
    }

    /** Opens the presets panel over the editor. */
    PresetPanel& openPanel()
    {
        auto* editor = face();
        PresetPanel::Handlers handlers;
        handlers.load = [this] (const juce::File& file)
        {
            if (file == juce::File())
                presets.loadInit();
            else
                report (presets.load (file), "Couldn't load that preset");
            refresh();
        };
        handlers.key    = [this] (PresetPanel::Key key) { press (key); };
        handlers.closed = [this] { closePanelSoon(); };
        panel = std::make_unique<PresetPanel> (presets, std::move (handlers));
        editor->addAndMakeVisible (*panel);
        panel->setBounds (editor->getLocalBounds());
        const float s = (float) editor->getWidth() / 360.0f;
        panel->setAnchor ((float) editor->getLocalArea (this, getLocalBounds()).getBottom() / s + 6.0f);
        panel->focus();
        return *panel;
    }

    void closePanel()
    {
        panel.reset();
    }

    /** Closes the panel once the call that asked for it has returned (it may be the panel's own). */
    void closePanelSoon()
    {
        juce::Component::SafePointer<PresetButton> safe (this);
        juce::MessageManager::callAsync ([safe]
        {
            if (auto* button = safe.getComponent())
                button->closePanel();
        });
    }

    PresetPanel* getPanel() noexcept { return panel.get(); }

    /** What a panel key does. */
    void press (PresetPanel::Key key)
    {
        using Key = PresetPanel::Key;
        if (key == Key::save)
            startNaming();
        else if (key == Key::update)
            report (presets.update(), "Couldn't update the preset");
        else if (key == Key::remove)
            startDeleting();
        else if (key == Key::importFile)
            chooseImportFile();
        else if (key == Key::exportFile)
            chooseExportFile();
        else if (key == Key::folder)
            presets.getFolder().revealToUser();
        refresh();
        reloadPanel();
    }

    /** Saves under `name` (replacing a preset of that name). */
    void saveAs (const juce::String& newName)
    {
        report (presets.save (newName), "Couldn't save the preset");
        refresh();
        reloadPanel();
    }

    /** Opens the name prompt over the editor (and the panel), offering the
        current name; finishNaming() closes it, saving on 1. */
    PresetNamePrompt& startNaming()
    {
        auto& naming = show (std::make_unique<PresetNamePrompt> (presets, shownName, keys));
        naming.setOnFinish ([this] (int result) { finishNaming (result); });
        return naming;
    }

    void finishNaming (int result)
    {
        auto* naming = getPrompt();
        if (naming == nullptr)
            return;
        const auto newName = naming->field().getText();
        prompt.reset();
        if (result == 1)
            saveAs (newName);
        afterPrompt();
    }

    /** Asks over the editor before deleting the current preset (nothing if it
        isn't saved); finishDeleting() closes it, deleting on 1. */
    PresetDeletePrompt* startDeleting()
    {
        if (! presets.currentIsSaved())
            return nullptr;
        auto& deleting = show (std::make_unique<PresetDeletePrompt> (presets.getCurrentName(), keys));
        deleting.setOnFinish ([this] (int result) { finishDeleting (result); });
        return &deleting;
    }

    void finishDeleting (int result)
    {
        auto* deleting = getDeletePrompt();
        if (deleting == nullptr)
            return;
        const auto doomed = deleting->getPresetName();
        prompt.reset();
        if (result == 1)
            report (presets.remove (doomed), "Couldn't delete the preset");
        afterPrompt();
    }

    PresetNamePrompt*   getPrompt() noexcept       { return dynamic_cast<PresetNamePrompt*> (prompt.get()); }
    PresetDeletePrompt* getDeletePrompt() noexcept { return dynamic_cast<PresetDeletePrompt*> (prompt.get()); }

private:
    /** A part of the window that clicks: painted by the window. */
    struct Zone final : public juce::Button
    {
        Zone() : juce::Button ({}) {}
        void paintButton (juce::Graphics&, bool, bool) override {}
        void buttonStateChanged() override
        {
            if (auto* parent = getParentComponent())
                parent->repaint();
        }
    };

    /** Puts a prompt over the editor, replacing any other. */
    template <typename Prompt>
    Prompt& show (std::unique_ptr<Prompt> made)
    {
        auto& shown = *made;
        prompt = std::move (made);
        auto* editor = face();
        editor->addAndMakeVisible (shown);
        shown.setBounds (editor->getLocalBounds());
        shown.focus();
        return shown;
    }

    /** The editor the prompts and the panel go over (in a standalone app, not its window). */
    juce::Component* face()
    {
        if (auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>())
            return editor;
        return getTopLevelComponent();
    }

    void afterPrompt()
    {
        refresh();
        reloadPanel();
        if (panel != nullptr)
            panel->focus();
    }

    void reloadPanel()
    {
        if (panel != nullptr)
            panel->reload();
    }

    void fitLabel()
    {
        const auto text = shownName.isEmpty() ? juce::String ("PRESETS") : shownName.toUpperCase();
        name.setTitle ("Presets: " + (shownName.isEmpty() ? juce::String ("none in use") : shownName));
        label = name.getWidth() > 0 ? Zanders::Fonts::fitted (windowFont ((float) getHeight()), text, (float) name.getWidth() - 8.0f)
                                    : text;
        repaint();
    }

    void chooseExportFile()
    {
        const auto fileName = shownName.isNotEmpty() ? shownName : juce::String ("Saturator preset");
        chooser = std::make_unique<juce::FileChooser> ("Export the preset",
                                                       juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                                                           .getChildFile (juce::File::createLegalFileName (fileName) + PresetManager::fileExtension),
                                                       juce::String ("*") + PresetManager::fileExtension);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                | juce::FileBrowserComponent::warnAboutOverwriting,
                              [safe = juce::Component::SafePointer (this)] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult() != juce::File())
                report (safe->presets.exportTo (fc.getResult()), "Couldn't export the preset");
        });
    }

    void chooseImportFile()
    {
        chooser = std::make_unique<juce::FileChooser> ("Import a preset", juce::File(), juce::String ("*") + PresetManager::fileExtension);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer (this)] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().existsAsFile())
            {
                report (safe->presets.importFrom (fc.getResult()), "Couldn't import that preset");
                safe->refresh();
                safe->reloadPanel();
            }
        });
    }

    static void report (const juce::String& error, const juce::String& title)
    {
        if (error.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, error);
    }

    // The window's legend: 11 px at its 18 px height, 0.12 em.
    static juce::Font windowFont (float heightPx) { return Saturator::Fonts::sans (11.0f * heightPx / 18.0f, true, 0.12f); }

    PresetManager&                     presets;
    juce::LookAndFeel&                 keys;     // the prompts' keys
    Zone                               previous, next, name;
    std::unique_ptr<PresetPrompt>      prompt;   // naming or deleting, over the editor
    std::unique_ptr<PresetPanel>       panel;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String                       shownName { "?" };   // forces the first label
    juce::String                       label;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PresetButton)
};
