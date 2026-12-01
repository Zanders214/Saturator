cmake_minimum_required(VERSION 3.22)

project(Saturator VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE acquisition
#
# Default: pull a pinned JUCE release via FetchContent (single source of truth,
# no submodules to keep in sync).
#
# Override: pass -DJUCE_PATH=/path/to/JUCE to use a local/vendored checkout
# instead. Useful in locked-down CI / containers where cloning from GitHub is
# blocked by network policy.
# ---------------------------------------------------------------------------
if(DEFINED JUCE_PATH)
    message(STATUS "Saturator: using vendored JUCE at ${JUCE_PATH}")
    add_subdirectory(${JUCE_PATH} juce_build)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(SATURATOR_FORMATS VST3 AU Standalone)
if(APPLE OR WIN32)
    list(APPEND SATURATOR_FORMATS AAX)
endif()

juce_add_plugin(Saturator
    COMPANY_NAME                "ZandersAudio"
    BUNDLE_ID                   com.zandersaudio.saturator
    PLUGIN_MANUFACTURER_CODE    Zand
    PLUGIN_CODE                 Zsat
    FORMATS                     ${SATURATOR_FORMATS}
    PRODUCT_NAME                "ZandersSaturator"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Distortion
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AAX_IDENTIFIER              com.zandersaudio.saturator
    AAX_CATEGORY                AAX_ePlugInCategory_Harmonic
    DISABLE_AAX_MULTI_MONO      TRUE)

juce_generate_juce_header(Saturator)

# The design system's two faces (Barlow Condensed, IBM Plex Mono; SIL OFL),
# embedded so the faceplate looks the same on every computer. See Fonts/.
juce_add_binary_data(SaturatorFonts SOURCES
    Fonts/BarlowCondensed-SemiBold.ttf
    Fonts/BarlowCondensed-Bold.ttf
    Fonts/IBMPlexMono-Medium.ttf)

# Plugin translation units, shared with the headless console drivers (rt_check /
# perf_bench) so they exercise the exact same code the host runs. The editor
# sources are included because PluginProcessor::createEditor() references them at
# link time.
set(SATURATOR_APP_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/PresetManager.cpp
    Source/Zanders/ZandersTheme.cpp
    Source/Zanders/ZandersLookAndFeel.cpp)

target_sources(Saturator PRIVATE ${SATURATOR_APP_SOURCES})

target_compile_definitions(Saturator
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JucePlugin_AAXDisableAudioSuite=1)

target_link_libraries(Saturator
    PRIVATE
        SaturatorFonts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---------------------------------------------------------------------------
# Unit tests for the DSP core (SaturatorEngine). Headless and framework-free,
# so they run on every platform without a display. Run with: ctest --test-dir build
# ---------------------------------------------------------------------------
option(SATURATOR_BUILD_TESTS "Build SaturatorEngine unit tests" ON)
option(SATURATOR_ENABLE_COVERAGE "Instrument the unit tests for gcov/llvm coverage" OFF)

# Opt-in performance / real-time-safety targets. OFF by default so normal and
# release builds stay lean; CI flips them on for the dedicated jobs.
option(SATURATOR_RT_SANITIZE "Build rt_check with clang RealtimeSanitizer (needs clang>=20)" OFF)
option(SATURATOR_BUILD_BENCH "Build the perf_bench micro-benchmark (fetches nanobench)"        OFF)

if(SATURATOR_BUILD_TESTS)
    enable_testing()

    add_executable(SaturatorTests Tests/SaturatorEngineTests.cpp)
    target_include_directories(SaturatorTests PRIVATE Source)
    target_compile_definitions(SaturatorTests PRIVATE
        JUCE_STANDALONE_APPLICATION=1
        JUCE_USE_CURL=0
        JUCE_WEB_BROWSER=0)
    target_link_libraries(SaturatorTests
        PRIVATE
            juce::juce_audio_basics
            juce::juce_dsp
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags)

    # Coverage instrumentation for the DSP core, fed to SonarQube from CI. Only
    # the test target is instrumented, and -O0 keeps gcov's line mapping honest.
    if(SATURATOR_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(SaturatorTests PRIVATE --coverage -O0 -g)
        target_link_options(SaturatorTests PRIVATE --coverage)
    endif()

    add_test(NAME SaturatorEngine COMMAND SaturatorTests)

    # The editor's numeric model and the curves are pure and framework-free, so
    # they get their own tiny test target with no JUCE dependency at all.
    add_executable(SaturatorVisualModelTests Tests/SaturatorVisualModelTests.cpp)
    target_include_directories(SaturatorVisualModelTests PRIVATE Source)

    if(SATURATOR_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(SaturatorVisualModelTests PRIVATE --coverage -O0 -g)
        target_link_options(SaturatorVisualModelTests PRIVATE --coverage)
    endif()

    add_test(NAME SaturatorVisualModel COMMAND SaturatorVisualModelTests)

    # Host-facing wrapper + editor: the real processor and UI, rendered offscreen.
    # Built from the same translation units as the plugin, like rt_check below.
    juce_add_console_app(SaturatorPluginTests PRODUCT_NAME "SaturatorPluginTests")
    juce_generate_juce_header(SaturatorPluginTests)
    target_sources(SaturatorPluginTests PRIVATE Tests/PluginTests.cpp ${SATURATOR_APP_SOURCES})
    target_include_directories(SaturatorPluginTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_definitions(SaturatorPluginTests PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JUCE_MODAL_LOOPS_PERMITTED=1        # lets the test pump the message loop
        JucePlugin_Name="ZandersSaturator")
    target_link_libraries(SaturatorPluginTests PRIVATE
        SaturatorFonts
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

    if(SATURATOR_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(SaturatorPluginTests PRIVATE --coverage -O0 -g)
        target_link_options(SaturatorPluginTests PRIVATE --coverage)
    endif()

    # JUCE's GUI layer needs an X display on Linux; CI has no screen, so run the
    # editor tests inside a virtual one when xvfb-run is available.
    set(SATURATOR_GUI_TEST_LAUNCHER "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(XVFB_RUN xvfb-run)
        if(XVFB_RUN)
            set(SATURATOR_GUI_TEST_LAUNCHER ${XVFB_RUN} -a)
        endif()
    endif()
    add_test(NAME SaturatorPlugin COMMAND ${SATURATOR_GUI_TEST_LAUNCHER} $<TARGET_FILE:SaturatorPluginTests>)
endif()

# ---------------------------------------------------------------------------
# Real-time-safety check (clang RealtimeSanitizer). A headless console app that
# runs the real audio callback under -fsanitize=realtime so any malloc / lock /
# syscall on the audio thread fails the build. Needs clang >= 20; CI runs it on
# Linux only. Defining SATURATOR_RT_NONBLOCKING as the clang attribute here is what
# arms the [[clang::nonblocking]] annotation on SaturatorEngine::process.
# ---------------------------------------------------------------------------
if(SATURATOR_RT_SANITIZE)
    juce_add_console_app(rt_check PRODUCT_NAME "rt_check")
    juce_generate_juce_header(rt_check)
    set_target_properties(rt_check PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(rt_check PRIVATE Tests/rt_check.cpp ${SATURATOR_APP_SOURCES})
    target_include_directories(rt_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_definitions(rt_check PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JucePlugin_Name="ZandersSaturator"
        "SATURATOR_RT_NONBLOCKING=[[clang::nonblocking]]")   # CMake passes brackets fine inside quotes
    target_compile_options(rt_check PRIVATE -fsanitize=realtime)
    target_link_options   (rt_check PRIVATE -fsanitize=realtime)
    target_link_libraries(rt_check PRIVATE
        SaturatorFonts
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

# ---------------------------------------------------------------------------
# Performance micro-benchmark (nanobench). A headless console app that measures
# the per-block cost of the full chain and writes a github-action-benchmark
# JSON file for the perf workflow's trend dashboard.
# ---------------------------------------------------------------------------
if(SATURATOR_BUILD_BENCH)
    include(FetchContent)
    FetchContent_Declare(nanobench
        GIT_REPOSITORY https://github.com/martinus/nanobench.git
        GIT_TAG        v4.3.11
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(nanobench)

    juce_add_console_app(perf_bench PRODUCT_NAME "perf_bench")
    juce_generate_juce_header(perf_bench)
    set_target_properties(perf_bench PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(perf_bench PRIVATE Tests/perf_bench.cpp ${SATURATOR_APP_SOURCES})
    target_include_directories(perf_bench PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
        ${nanobench_SOURCE_DIR}/src/include)   # we define ANKERL_NANOBENCH_IMPLEMENT ourselves
    target_compile_definitions(perf_bench PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
        JucePlugin_Name="ZandersSaturator")
    target_link_libraries(perf_bench PRIVATE
        SaturatorFonts
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags      # built as the plug-in is, so it measures what ships
        juce::juce_recommended_warning_flags)
endif()
