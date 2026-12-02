cmake_minimum_required(VERSION 3.22)
project(KickBassAlign VERSION 0.1.0)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(KickBassAlign
    COMPANY_NAME "YourName"
    PLUGIN_MANUFACTURER_CODE Ynam
    PLUGIN_CODE Kbal
    FORMATS VST3 AU Standalone
    PRODUCT_NAME "Kick Bass Align"
    COPY_PLUGIN_AFTER_BUILD TRUE   # installs the AU/VST3 into your user plug-in folders
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE)

target_sources(KickBassAlign PRIVATE
    Source/PluginProcessor.cpp)

target_compile_definitions(KickBassAlign PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(KickBassAlign PRIVATE
    juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
