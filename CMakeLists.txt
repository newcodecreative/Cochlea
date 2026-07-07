cmake_minimum_required(VERSION 3.22)

project(COCHLEA VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(JUCE_DIR "$ENV{HOME}/AudioPlugins/JUCE")
add_subdirectory(${JUCE_DIR} JUCE)

juce_add_plugin(COCHLEA
    COMPANY_NAME "New Code Creative"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE
    PLUGIN_MANUFACTURER_CODE Nwcc
    PLUGIN_CODE Coch
    BUNDLE_ID "com.NewCodeCreative.COCHLEA"
    FORMATS AU VST3
    PRODUCT_NAME "COCHLEA"
)

juce_add_binary_data(CochleaData
    SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/COCHLEA_BG.jpg
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/Main_Knob.png
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/Mix_Knob.png
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/dot_off.png
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/dot_on.png
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/autogain_off.png
        ${CMAKE_CURRENT_SOURCE_DIR}/Assets/autogain_on.png
)

target_sources(COCHLEA
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/ErbBandProcessor.h
)

target_include_directories(COCHLEA
    PRIVATE
        Source
)

target_compile_definitions(COCHLEA
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(COCHLEA
    PRIVATE
        CochleaData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)