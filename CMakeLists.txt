cmake_minimum_required(VERSION 3.22)

project(Lattice VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

option(PS2D_BUILD_PLUGIN "Build the JUCE plugin (VST3/AU/Standalone)" ON)
option(PS2D_BUILD_TESTS  "Build the headless engine tests" ON)

# ---------------------------------------------------------------------------
# Physics engine: plain C++17, no JUCE.
add_library(ps2d_engine STATIC
    Source/engine/Geometry.cpp
    Source/engine/Engine.cpp)
target_include_directories(ps2d_engine PUBLIC Source/engine)
set_target_properties(ps2d_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
# The inner loops are simple stencils; AVX2/FMA roughly doubles their speed on x86.
# Every x86 desktop CPU since 2013 (Haswell / Ryzen) has AVX2. Turn off for older machines.
option(PS2D_AVX2 "Build the engine for x86 CPUs with AVX2 + FMA" ON)
if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")          # clang-cl (Visual Studio -T ClangCL)
    target_compile_options(ps2d_engine PRIVATE /O2 /clang:-O3 /clang:-ffast-math /clang:-fno-finite-math-only)
    if(PS2D_AVX2)
        target_compile_options(ps2d_engine PRIVATE -mavx2 -mfma)
    endif()
elseif(MSVC)
    target_compile_options(ps2d_engine PRIVATE /O2 /fp:fast)
    if(PS2D_AVX2)
        target_compile_options(ps2d_engine PRIVATE /arch:AVX2)
    endif()
else()
    target_compile_options(ps2d_engine PRIVATE -O3 -ffast-math -fno-finite-math-only)
    if(PS2D_AVX2)
        if(APPLE)
            target_compile_options(ps2d_engine PRIVATE "SHELL:-Xarch_x86_64 -mavx2" "SHELL:-Xarch_x86_64 -mfma")
        elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
            target_compile_options(ps2d_engine PRIVATE -mavx2 -mfma)
        endif()
    endif()
endif()

if(PS2D_BUILD_TESTS)
    add_executable(engine_tests tests/engine_tests.cpp)
    target_link_libraries(engine_tests PRIVATE ps2d_engine)
    if(MSVC)
        target_compile_definitions(engine_tests PRIVATE _USE_MATH_DEFINES)   # M_PI
    else()
        target_compile_options(engine_tests PRIVATE -O2)
    endif()
endif()

# ---------------------------------------------------------------------------
if(PS2D_BUILD_PLUGIN)
    include(FetchContent)
    # Set FETCHCONTENT_SOURCE_DIR_JUCE to use a local JUCE checkout instead.
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)

    set(PS2D_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND PS2D_FORMATS AU)
    endif()

    juce_add_plugin(Lattice
        COMPANY_NAME "TNAziz"
        BUNDLE_ID "com.tnaziz.lattice"
        PLUGIN_MANUFACTURER_CODE Tnaz
        PLUGIN_CODE Ltce
        PRODUCT_NAME "Lattice"
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Instrument Synth
        AU_MAIN_TYPE kAudioUnitType_MusicDevice
        FORMATS ${PS2D_FORMATS})

    target_sources(Lattice PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/ui/MeshCanvas.cpp)

    target_compile_definitions(Lattice PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0)

    target_link_libraries(Lattice
        PRIVATE
            ps2d_engine
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endif()

# Dev-only: offscreen editor snapshots for headless UI checks.
option(PS2D_BUILD_DEV_TOOLS "Build developer tools (ui_snapshot)" OFF)
if(PS2D_BUILD_PLUGIN AND PS2D_BUILD_DEV_TOOLS)
    juce_add_console_app(ui_snapshot PRODUCT_NAME "ui_snapshot")
    target_sources(ui_snapshot PRIVATE tests/ui_snapshot.cpp)
    target_compile_definitions(ui_snapshot PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ui_snapshot PRIVATE Lattice ps2d_engine juce::juce_audio_utils juce::juce_dsp)
endif()
