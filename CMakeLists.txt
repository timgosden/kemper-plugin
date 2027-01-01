cmake_minimum_required(VERSION 3.22)
project(PlayerLink VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Use a local JUCE checkout if given, otherwise download it.
if(DEFINED JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_DIR}" juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

if(NOT DEFINED PLAYER_FORMATS)
    if(APPLE)
        set(PLAYER_FORMATS AU VST3)
    else()
        set(PLAYER_FORMATS VST3)
    endif()
endif()

set(PLAYER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/PlayerPort.cpp
    Source/KemperProtocol.cpp)

# An audio effect, so it sits on the guitar track (and later sends that track to the Player).
juce_add_plugin(PlayerLink
    COMPANY_NAME "Tim Gosden"   # the maker Logic lists it under: Tim's own tools, apart from Norcoast Audio's products. The codes stay, so songs and presets still find it
    BUNDLE_ID "com.norcoast.playerlink"
    PLUGIN_MANUFACTURER_CODE NCAU
    PLUGIN_CODE PlLk
    FORMATS ${PLAYER_FORMATS}
    PRODUCT_NAME "Player Link"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(PlayerLink PRIVATE ${PLAYER_SOURCES})

target_compile_definitions(PlayerLink PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(PlayerLink
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_devices
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# Developer tool: self test and panel screenshots without a plugin host.
option(PLAYER_BUILD_SHOT "Build the self test and screenshot tool" OFF)
if(PLAYER_BUILD_SHOT)
    juce_add_console_app(PlayerShot PRODUCT_NAME "PlayerShot")
    target_sources(PlayerShot PRIVATE Tools/Shot.cpp ${PLAYER_SOURCES})
    target_compile_definitions(PlayerShot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(PlayerShot PRIVATE juce::juce_audio_utils juce::juce_audio_devices
        juce::juce_recommended_config_flags)
endif()
