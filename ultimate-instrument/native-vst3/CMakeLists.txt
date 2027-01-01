cmake_minimum_required(VERSION 3.22)
project(MKMUltimateInstrument VERSION 0.1.0)

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.6
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_binary_data(MKMAssets SOURCES Assets/MKN_Cube.svg)

juce_add_plugin(MKMUltimateInstrument
  COMPANY_NAME "MKM"
  BUNDLE_ID "com.mkm.ultimateinstrument"
  PLUGIN_MANUFACTURER_CODE MrKl
  PLUGIN_CODE MKUI
  PRODUCT_NAME "MKM Ultimate Instrument"
  DESCRIPTION "MKM sample-based virtual instrument"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  FORMATS VST3 Standalone
  VST3_CATEGORIES Instrument Synth)

juce_generate_juce_header(MKMUltimateInstrument)

target_sources(MKMUltimateInstrument PRIVATE
  Source/PluginProcessor.cpp
  Source/PluginProcessor.h
  Source/PluginEditor.cpp
  Source/PluginEditor.h)

target_compile_features(MKMUltimateInstrument PRIVATE cxx_std_17)
target_compile_definitions(MKMUltimateInstrument PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(MKMUltimateInstrument PRIVATE
  MKMAssets
  juce::juce_audio_utils
  juce::juce_audio_formats
  juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags
         juce::juce_recommended_lto_flags
         juce::juce_recommended_warning_flags)
