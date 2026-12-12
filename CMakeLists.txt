cmake_minimum_required(VERSION 3.22)

# Static runtime on Windows, so the plugin does not need any extra Visual C++ files installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(CalmMaster VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(CALMMASTER_TESTS "Build the DSP test program" OFF)
if(CALMMASTER_TESTS)
    add_executable(dsp_test tests/dsp_test.cpp)
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(CalmMaster
    COMPANY_NAME "CalmComposer"
    PLUGIN_MANUFACTURER_CODE Clmc
    PLUGIN_CODE Clmm
    FORMATS VST3
    PRODUCT_NAME "CalmMaster"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx)

target_sources(CalmMaster PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(CalmMaster PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CalmMaster
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# ---- second plugin: CalmTrack (one instrument at a time)
juce_add_plugin(CalmTrack
    COMPANY_NAME "CalmComposer"
    PLUGIN_MANUFACTURER_CODE Clmc
    PLUGIN_CODE Clmt
    FORMATS VST3
    PRODUCT_NAME "CalmTrack"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx)

target_sources(CalmTrack PRIVATE
    Source/TrackProcessor.cpp
    Source/TrackEditor.cpp)

target_compile_definitions(CalmTrack PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CalmTrack
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(CALMMASTER_TESTS)
    juce_add_console_app(wrapper_test PRODUCT_NAME "wrapper_test")
    target_sources(wrapper_test PRIVATE tests/wrapper_test.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp
        Source/TrackProcessor.cpp Source/TrackEditor.cpp)
    target_compile_definitions(wrapper_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1 CM_NO_FACTORY=1)
    target_link_libraries(wrapper_test PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
