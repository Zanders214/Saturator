# ZandersSaturator

[![Quality Gate Status](https://sonarcloud.io/api/project_badges/measure?project=tape-stop_saturator&metric=alert_status)](https://sonarcloud.io/summary/new_code?id=tape-stop_saturator)

A saturation plugin for DAWs (VST3 / AU / AAX / Standalone), built with
[JUCE](https://juce.com), in the Zanders Plugins Designs rack look. Push a signal
into one of four curves with **DRIVE**, pick its **CHARACTER**, and shape what
comes out with **BIAS**, **TONE** and **MIX**. **AUTO GAIN** keeps the level steady
as you drive harder, so you hear the colour rather than the loudness.

```
input ──┬──> 4x up ─> DRIVE + BIAS ─> curve ─> 4x down ─> DC block ─> TONE ─> AUTO GAIN ──┐
        └──────────────────── dry, delayed by the oversampling's latency ─────────── MIX ──┴─> OUTPUT
```

The curve runs at four times the sample rate, so the harmonics it makes above the
original Nyquist are filtered out instead of folding back down as aliasing. The dry
signal is delayed by exactly the oversampling's latency (a few samples, reported to
the host), so MIX blends the two in phase.

## Characters

The four keys under the LED strip pick the curve. Every curve passes through zero
with a slope of one, so a quiet signal comes out at the level it went in and DRIVE
alone decides how hard it's pushed.

| Key      | Curve | Sound |
|----------|-------|-------|
| **TAPE** | `tanh`, symmetric | Soft, rounds the peaks off gently. Odd harmonics. |
| **TUBE** | asymmetric: the negative half flattens earlier and lower | Warm, with even harmonics of its own. |
| **CLIP** | straight to 0.8, a short rounded knee, a hard ceiling at full scale | Bright and dense. |
| **FOLD** | a sine wavefolder | Past full scale the wave folds back on itself, so pushing harder makes new harmonics rather than a ceiling. |

Switching character crossfades from the old curve to the new one over 10 ms, so it
can be automated without clicks.

## Controls

| Control       | What it does |
|---------------|--------------|
| **DRIVE**     | The big knob: 0 to +36 dB into the curve (25% = +9 dB by default). |
| **TAPE / TUBE / CLIP / FOLD** | The character (see above). The lit lamp is the one in use. |
| **AUTO GAIN** | The header key. Lit (the default): the level comes back down as DRIVE rises, so a -12 dBFS signal comes out about as loud as it went in, whatever the settings. |
| **TONE**      | Tilts the treble down (left) or up (right) by up to 6 dB, around 800 Hz. Flat by default. |
| **BIAS**      | Shifts the wave before the curve (and takes the shift back out after it), so the two halves of the wave meet different parts of the curve: more even harmonics, like a tape machine or a tube biased off-centre. |
| **MIX**       | How much of the saturated signal to blend with the clean one (parallel saturation). |
| **OUTPUT**    | The level out, -24 to +12 dB. |
| **Presets**   | The window in the header: the preset in use, arrows to step through them, and the presets panel (see below). |
| **Theme**     | Under AUTO GAIN: Auto (follow the computer), Light or Dark, shared by every Zanders plug-in. |

Double-click any control to return it to its default.

### Meters

- **IN / HEAT / OUT**: the input's peak level (green), how hard the curve is pushed
  (red: how much it takes off the driven peak, 0% while it's still on the straight
  part), and the output's peak level (blue).
- **TRANSFER**: the curve itself, as an LED meter. Each of the 30 columns is an input
  level from -36 dBFS (left) to 0 dBFS (right), as tall as that level comes out
  (after AUTO GAIN). A straight diagonal is clean; the more the columns flatten
  towards the right, the harder the curve squashes the peaks, and with FOLD they fall
  back down. The columns light up to the input's current peak, so you see where on
  the curve the music sits. The readout shows the character and the drive in dB.

## Presets

The preset window in the header shows the preset in use. Its arrows load the previous
and next preset in the folder; a click on the name opens the **presets panel**: click
a preset to load it and keep listening, double-click to load it and close the panel.
Its keys: **SAVE AS**, **UPDATE**, **DELETE** (asks first), **IMPORT**, **EXPORT** and
**FOLDER**. **Init** at the top of the list goes back to the defaults. A preset is the
whole sound: every control above. Presets are `.saturator` files in
`~/Library/Audio/Presets/Zanders/Saturator` on a Mac (the app-data folder's
`Zanders/Saturator/Presets` elsewhere). The name of the preset in use is saved with
your project.

Saturator comes with eight presets, written into the folder the first time you browse
them (delete any you don't want; they won't come back):

| Preset | What it does |
|--------|--------------|
| **Warm Tape** | TAPE at +12.6 dB with a little BIAS and a slightly darker top. |
| **Gentle Glue** | TAPE at +5.4 dB: barely there, just rounding the peaks. |
| **Tube Glow** | TUBE at +14.4 dB with some BIAS and a touch more air. |
| **Bass Grit** | TUBE driven hard with lots of BIAS, darker, at 75% MIX. |
| **Drum Crush** | CLIP at +25 dB, brighter, blended in at 60%. |
| **Parallel Smash** | CLIP at full drive, only 30% of it under the clean signal. |
| **Fold Lead** | FOLD at +16 dB, a little brighter, at 70% MIX. |
| **Lo-Fi Crunch** | FOLD pushed hard with BIAS and a dark top, half and half. |

## Building

JUCE is pulled automatically via CMake `FetchContent` (pinned to `8.0.4`):

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

In locked-down / offline environments, point at a local JUCE checkout instead:

```sh
cmake -B build -DJUCE_PATH=/path/to/JUCE
```

Built plugins land under `build/Saturator_artefacts/`.

On a Mac, a plug-in bundle that macOS has marked as quarantined won't load ("is
damaged and can't be opened"), and JUCE's own post-build step, which loads the VST3
to write its `moduleinfo.json`, fails on it too. Clear the mark and build again:

```sh
xattr -dr com.apple.quarantine build/Saturator_artefacts
```

### AAX (Pro Tools)

On macOS and Windows the build also makes an AAX plug-in,
`build/Saturator_artefacts/Release/AAX/ZandersSaturator.aaxplugin`. Linux has no AAX,
so it builds VST3 and Standalone only. JUCE 8 ships the AAX SDK in its
`juce_audio_plugin_client` module, so there is nothing extra to download. The AAX
offers mono and stereo inserts; multi-mono and AudioSuite are switched off.

Pro Tools only loads AAX plug-ins signed with PACE's wraptool. An unsigned build
(every local build, and every CI build without the signing secrets) loads only in
**Pro Tools Developer**. To try it, copy the `.aaxplugin` to
`/Library/Application Support/Avid/Audio/Plug-Ins` (macOS) or
`C:\Program Files\Common Files\Avid\Audio\Plug-Ins` (Windows).

#### Signing

The release workflow signs the AAX with PACE's `wraptool` when these repository
secrets are set, and leaves it unsigned (with a notice in the run) when none are:

| Secret | Used for |
|---|---|
| `PACE_ACCOUNT`, `PACE_PASSWORD` | Your PACE / iLok developer account |
| `PACE_WCGUID` | The wrap configuration GUID PACE gives you for Saturator |
| `APPLE_CERTIFICATE_P12`, `APPLE_CERTIFICATE_PASSWORD` | Base64 of your Developer ID Application certificate (`.p12`) and its password (macOS) |
| `APPLE_SIGN_ID` | That certificate's identity, e.g. `Developer ID Application: Name (TEAMID)` (macOS) |
| `WINDOWS_CERTIFICATE_PFX`, `WINDOWS_CERTIFICATE_PASSWORD` | Base64 of your code-signing certificate (`.pfx`) and its password (Windows) |

If only some of a platform's secrets are set the release fails, rather than quietly
shipping an unsigned AAX. `wraptool` needs PACE's Eden tools and iLok License
Manager, which GitHub's hosted runners don't have, so signed releases need a runner
where they are installed (or the `PACE_WRAPTOOL` repository variable pointing at it).

## Tests

The DSP core (`SaturatorEngine`) and the curves have a headless, framework-free test
harness; the editor's numeric model has its own; and the processor and editor are
tested headlessly too (the real UI is rendered offscreen in both themes and at 2x; on
Linux this runs under `xvfb-run`):

```sh
ctest --test-dir build --output-on-failure
```

To look at the face without a host, set `SATURATOR_SNAPSHOT_DIR` when running the
plugin tests; they write `saturator-light.png` and `saturator-dark.png` there:

```sh
SATURATOR_SNAPSHOT_DIR=/tmp ./build/SaturatorPluginTests_artefacts/Release/SaturatorPluginTests
```

## Layout

```
Source/
  PluginProcessor.{h,cpp}    thin host wrapper + parameters (APVTS)
  ParamIDs.h                 the parameter IDs
  SaturatorCurves.h          the four curves, BIAS, heat and AUTO GAIN's level (pure, no JUCE)
  SaturatorEngine.h          host-agnostic DSP core: oversampling, curve, DC block, tone, mix
  SaturatorVisualModel.h     pure numbers behind the meters (drawn from SaturatorCurves)
  PresetManager.{h,cpp}      presets: the sound as a .saturator file, saved, loaded, exported, imported
  PluginEditor.{h,cpp}       the faceplate: knob, LED strip, character keys, TRANSFER meter, faders
  LevelStrip.h               the IN / HEAT / OUT LED strip
  TransferMeter.h            the TRANSFER LED meter
  PresetButton.h             the preset window (arrows, name) and the save / delete prompts
  PresetPanel.h              the presets panel: the list and its keys
  SaturatorTheme.h           what each design-system colour means here, fonts, value formatting
  SaturatorLookAndFeel.h     the shared Zanders look, as Saturator uses it
  RtSafety.h                 the [[clang::nonblocking]] hook for RealtimeSanitizer
  Zanders/                   Zanders Plugins Designs: theme tokens, look-and-feel, drawing, theme switch
Fonts/                       Barlow Condensed + IBM Plex Mono (SIL OFL), embedded as BinaryData
Tests/
  SaturatorEngineTests.cpp       curves and engine: harmonics, aliasing, latency, DC, levels, stability
  SaturatorVisualModelTests.cpp  the meters' numbers, pinned to the curves
  PluginTests.cpp                processor + editor: params, state, audio, presets, offscreen renders
  rt_check.cpp                   RealtimeSanitizer driver (every control sweeping)
  perf_bench.cpp                 nanobench benchmark of the audio callback
```

## UI

The editor is built from the **Zanders Plugins Designs** design system, natively in
JUCE (no WebView): a brushed-aluminium faceplate in light mode and black anodised in
dark mode, with corner screws, engraved legends, the knurled DRIVE knob with its
spun-metal cap, an LED strip, black push keys with lamps, the TRANSFER LED meter in a
recessed window, and faders in grooves. The face is authored at 360 x 590 and scales
proportionally from 1x to 2x. The meters' numbers come from `SaturatorVisualModel`,
which draws on the same `SaturatorCurves` the engine runs and is unit-tested against
them, so the picture can't drift from the sound.

`Source/Zanders/` is the design system's shared module (plug-in neutral, shared with
the other Zanders plug-ins): its tokens, look-and-feel and parts. Its two faces,
Barlow Condensed and IBM Plex Mono, are embedded as BinaryData (see `Fonts/`), as the
design system asks, so the face looks the same on every computer.

## CI

GitHub Actions builds on Linux/macOS/Windows, runs the unit tests, and validates the
VST3 with [`pluginval`](https://github.com/Tracktion/pluginval) at strictness level 5.
The macOS and Windows jobs also upload the unsigned AAX as its own artifact
(`Saturator-AAX-macOS` / `Saturator-AAX-Windows`). Alongside it:

- **SonarCloud** analyses `Source/` with test coverage from the unit tests;
- **Performance Gates** runs the audio callback under clang's RealtimeSanitizer, so
  any allocation, lock or system call on the audio thread fails the build;
- **Performance Benchmark** times the audio callback with nanobench and charts it on
  the `gh-pages` branch, alerting on a regression past 150%.

When a pull request from `dev` is merged into `main`, the release workflow builds and
tests all three platforms and publishes a GitHub Release containing:

- a Windows x64 ZIP (VST3, AAX and standalone app),
- a Linux x64 tarball (VST3 and standalone app), and
- a universal macOS installer package (Apple Silicon and Intel).

The macOS installer puts the VST3 in `/Library/Audio/Plug-Ins/VST3`, the AU in
`/Library/Audio/Plug-Ins/Components`, the AAX in
`/Library/Application Support/Avid/Audio/Plug-Ins`, and the standalone app in
`/Applications`. On Windows, copy the ZIP's `AAX/ZandersSaturator.aaxplugin` to
`C:\Program Files\Common Files\Avid\Audio\Plug-Ins`. After installation, restart your
DAW so it scans the newly installed plug-in. The AAX is only PACE-signed when the
signing secrets are set (see [Signing](#signing)).
