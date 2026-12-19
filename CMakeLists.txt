cmake_minimum_required(VERSION 3.22)
project(LM18AdaptiveTrigger VERSION 0.6.0 LANGUAGES CXX)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(LM18AdaptiveTrigger
 COMPANY_NAME LM18
 BUNDLE_ID com.lm18.adaptivetrigger
 PLUGIN_MANUFACTURER_CODE Lm18
 PLUGIN_CODE Lmat
 FORMATS VST3
 PRODUCT_NAME "LM18 - Adaptive Trigger"
 IS_SYNTH FALSE
 NEEDS_MIDI_INPUT FALSE
 NEEDS_MIDI_OUTPUT TRUE
 IS_MIDI_EFFECT FALSE
 COPY_PLUGIN_AFTER_BUILD FALSE
)
juce_generate_juce_header(LM18AdaptiveTrigger)
target_sources(LM18AdaptiveTrigger PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_features(LM18AdaptiveTrigger PRIVATE cxx_std_17)
target_compile_definitions(LM18AdaptiveTrigger PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(LM18AdaptiveTrigger PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags juce::juce_recommended_warning_flags juce::juce_recommended_lto_flags)
