cmake_minimum_required(VERSION 3.22)

project(VocalCloner VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment version")
endif()

option(VOCALCLONER_BUILD_TESTS "Build unit tests" ON)
option(VOCALCLONER_COPY_PLUGIN_AFTER_BUILD "Copy built plugin to system plugin folder" OFF)
set(DJ101_DEFAULT_SERVER_URL "" CACHE STRING "Baked-in DJ 101 Voice Service URL (hidden from end users)")

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/DJ101BuildConfig.h"
    "#pragma once\n#define DJ101_DEFAULT_SERVER_URL \"${DJ101_DEFAULT_SERVER_URL}\"\n"
)

include(FetchContent)

set(JUCE_ENABLE_MODULE_SOURCE_GROUPS ON)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.9
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

set(VOCALCLONER_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND VOCALCLONER_FORMATS AU)
endif()

# Shared core library (DSP, API clients, file IO, settings) used by both the plugin and unit tests
add_library(VocalClonerCore STATIC
    src/dsp/PitchCorrector.cpp
    src/dsp/PitchCorrector.h
    src/dsp/ClipEngine.cpp
    src/dsp/ClipEngine.h
    src/dsp/TrackDeck.cpp
    src/dsp/TrackDeck.h
    src/api/VoiceProvider.h
    src/api/KitsAiClient.cpp
    src/api/KitsAiClient.h
    src/api/ElevenLabsClient.cpp
    src/api/ElevenLabsClient.h
    src/api/CustomHttpClient.cpp
    src/api/CustomHttpClient.h
    src/util/AudioFileIO.cpp
    src/util/AudioFileIO.h
    src/util/SecureSettings.cpp
    src/util/SecureSettings.h
)

target_include_directories(VocalClonerCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}/generated
)

target_link_libraries(VocalClonerCore PUBLIC
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
)

target_compile_definitions(VocalClonerCore PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_REPORT_JUCE_APP_USAGE=0
)

if(UNIX AND NOT APPLE)
    find_package(CURL REQUIRED)
    target_link_libraries(VocalClonerCore PUBLIC CURL::libcurl)
endif()

juce_add_binary_data(VocalClonerAssets
    HEADER_NAME "BinaryData.h"
    NAMESPACE "VocalClonerData"
    SOURCES
        assets/dj101_logo.png
)

juce_add_plugin(VocalCloner
    COMPANY_NAME "DJ 101"
    BUNDLE_ID "com.dj101.vocalcloner"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${VOCALCLONER_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Dj01
    PLUGIN_CODE Vcl1
    FORMATS ${VOCALCLONER_FORMATS}
    PRODUCT_NAME "DJ 101 VocalCloner"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "DJ 101 VocalCloner uses microphone input in standalone mode to record vocal takes for conversion."
)

target_sources(VocalCloner PRIVATE
    src/PluginProcessor.cpp
    src/PluginProcessor.h
    src/PluginEditor.cpp
    src/PluginEditor.h
)

target_link_libraries(VocalCloner PRIVATE
    VocalClonerCore
    VocalClonerAssets
    juce::juce_audio_utils
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

target_compile_definitions(VocalCloner PUBLIC
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=1
    JUCE_USE_MP3AUDIOFORMAT=1
)

if(VOCALCLONER_BUILD_TESTS)
    enable_testing()
    add_executable(VocalClonerTests
        tests/VocalClonerTests.cpp
    )
    target_link_libraries(VocalClonerTests PRIVATE
        VocalClonerCore
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )
    add_test(NAME VocalClonerUnitTests COMMAND VocalClonerTests)
endif()
