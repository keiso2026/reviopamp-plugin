# =====================================================================
# ReviOpAmp - op-amp stage saturator (keiso)
# Plugin code ROPA / manufacturer code Keis / bundle
# com.keiso.reviopamp are identifiers: never change after shipping.
# =====================================================================
cmake_minimum_required(VERSION 3.22)
# Deployment target MUST be set before project() (standing rule).
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
project(ReviOpAmp VERSION 1.0.0)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(ReviOpAmp
    COMPANY_NAME "keiso"
    COMPANY_COPYRIGHT "Copyright (c) 2026 keiso"
    BUNDLE_ID "com.keiso.reviopamp"
    PLUGIN_MANUFACTURER_CODE Keis
    PLUGIN_CODE ROPA
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "ReviOpAmp"
    DESCRIPTION "Op-amp stage saturator with five classic device models"
    # Effect default. For an instrument set IS_SYNTH TRUE and
    # NEEDS_MIDI_INPUT TRUE instead.
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Distortion
    AU_MAIN_TYPE kAudioUnitType_Effect)
juce_generate_juce_header(ReviOpAmp)
target_sources(ReviOpAmp PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ParameterSnapshot.h Source/PluginDSP.h)
target_compile_definitions(ReviOpAmp PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(ReviOpAmp PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Headless DSP test harness (Linux local check). Build with
# -DREVIOPAMP_BUILD_TESTS=ON and run the produced console app.
option(REVIOPAMP_BUILD_TESTS "Build the DSP test harness" OFF)
if(REVIOPAMP_BUILD_TESTS)
    juce_add_console_app(ReviOpAmpTest PRODUCT_NAME "ReviOpAmpTest" VERSION 1.0.0)
    juce_generate_juce_header(ReviOpAmpTest)
    target_sources(ReviOpAmpTest PRIVATE Test/TestMain.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ParameterSnapshot.h Source/PluginDSP.h)
    target_compile_definitions(ReviOpAmpTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="ReviOpAmp" JucePlugin_Desc="Op-amp stage saturator with five classic device models" JucePlugin_Manufacturer="keiso" JucePlugin_ManufacturerCode=0x4b656973 JucePlugin_PluginCode=0x524F5041 JucePlugin_VersionString="1.0.0")
    target_link_libraries(ReviOpAmpTest PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# UI capture tool (Linux local check): renders the editor without a
# window frame to ui-capture.png in the project folder. Build with
# -DREVIOPAMP_BUILD_CAPTURE=ON, run the console app from the
# project folder, then LOOK at the PNG for overflow / overlap /
# clipped labels (standing rule, 2026-12-07).
option(REVIOPAMP_BUILD_CAPTURE "Build the UI capture tool" OFF)
if(REVIOPAMP_BUILD_CAPTURE)
    juce_add_console_app(ReviOpAmpCapture PRODUCT_NAME "ReviOpAmpCapture" VERSION 1.0.0)
    juce_generate_juce_header(ReviOpAmpCapture)
    target_sources(ReviOpAmpCapture PRIVATE Tools/CaptureMain.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ParameterSnapshot.h Source/PluginDSP.h)
    target_compile_definitions(ReviOpAmpCapture PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="ReviOpAmp" JucePlugin_Desc="Op-amp stage saturator with five classic device models" JucePlugin_Manufacturer="keiso" JucePlugin_ManufacturerCode=0x4b656973 JucePlugin_PluginCode=0x524F5041 JucePlugin_VersionString="1.0.0")
    target_link_libraries(ReviOpAmpCapture PRIVATE juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
