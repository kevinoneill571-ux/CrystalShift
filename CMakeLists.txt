cmake_minimum_required(VERSION 3.22)
project(CrystalShift VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

# Point -DJUCE_DIR=/path/to/JUCE at a local checkout, or let CMake fetch it.
set(JUCE_DIR "" CACHE PATH "Local JUCE checkout (optional)")
if(JUCE_DIR)
    add_subdirectory(${JUCE_DIR} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# KobDSP: shared header-only DSP (the output Low Cut / Hi Cut). Uses -DKOBDSP_DIR=..., else a
# KobDSP checkout next to this one (../KobDSP), else fetches it from GitHub.
set(KOBDSP_DIR "" CACHE PATH "Local KobDSP checkout (optional)")
if(NOT KOBDSP_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../KobDSP/CMakeLists.txt")
    set(KOBDSP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../KobDSP")
endif()
if(KOBDSP_DIR)
    add_subdirectory(${KOBDSP_DIR} KobDSP)
else()
    include(FetchContent)
    FetchContent_Declare(KobDSP GIT_REPOSITORY https://github.com/kevinoneill571-ux/KobDSP.git GIT_TAG main GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(KobDSP)
endif()

juce_add_plugin(CrystalShift
    COMPANY_NAME "CrystalShift"
    BUNDLE_ID "com.crystalshift.ssbshifter"
    PLUGIN_MANUFACTURER_CODE Xtal
    PLUGIN_CODE XtSB
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "CrystalShift"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Modulation)

target_sources(CrystalShift PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(CrystalShift PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CrystalShift
    PRIVATE juce::juce_audio_utils juce::juce_dsp kobdsp::kobdsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Offline DSP tests (no JUCE needed)
add_executable(test_core tests/test_core.cpp)
target_include_directories(test_core PRIVATE Source)
target_link_libraries(test_core PRIVATE kobdsp::kobdsp)
