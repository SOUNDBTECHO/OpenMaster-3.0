cmake_minimum_required(VERSION 3.22)

project(OpenMaster VERSION 0.6.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(OM_BUILD_TESTS "Build the offline test runner" OFF)
set(OM_JUCE_DIR "" CACHE PATH "Optional path to a local JUCE checkout (otherwise JUCE is downloaded)")

if(OM_JUCE_DIR)
    add_subdirectory(${OM_JUCE_DIR} JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_binary_data(OpenMasterFonts
    HEADER_NAME BinaryData.h
    NAMESPACE BinaryData
    SOURCES
        Resources/Fonts/Inter-Regular.otf
        Resources/Fonts/Inter-SemiBold.otf
        Resources/Fonts/Inter-Bold.otf)

# The code normally lives in Source/. If newer files were uploaded to the top folder instead
# (easy to do with GitHub's web upload), use those. Reference.h exists only since 0.6.
set(OM_CODE_DIR Source)
set(OM_TESTS_FILE Tests/Tests.cpp)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Reference.h" AND NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Source/Reference.h")
    set(OM_CODE_DIR .)
    set(OM_TESTS_FILE Tests.cpp)
endif()
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${OM_CODE_DIR}/Reference.h")
    message(FATAL_ERROR "Source/Reference.h is missing: the code in this repository is older than its version number.")
endif()
message(STATUS "OpenMaster ${PROJECT_VERSION}: building the code in '${OM_CODE_DIR}'")

set(OM_SOURCES
    ${OM_CODE_DIR}/Params.cpp
    ${OM_CODE_DIR}/PluginProcessor.cpp
    ${OM_CODE_DIR}/PluginEditor.cpp)

if(APPLE)
    set(OM_FORMATS AU VST3 Standalone)
else()
    set(OM_FORMATS VST3 Standalone)
endif()

juce_add_plugin(OpenMaster
    COMPANY_NAME              "OpenMaster Audio"
    BUNDLE_ID                 "com.openmaster.plugin"
    PLUGIN_MANUFACTURER_CODE  Opma
    PLUGIN_CODE               Omst
    FORMATS                   ${OM_FORMATS}
    PRODUCT_NAME              "OpenMaster"
    IS_SYNTH                  FALSE
    NEEDS_MIDI_INPUT          FALSE
    NEEDS_MIDI_OUTPUT         FALSE
    IS_MIDI_EFFECT            FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD   FALSE
    VST3_CATEGORIES           Fx Mastering
    AU_MAIN_TYPE              kAudioUnitType_Effect)

target_sources(OpenMaster PRIVATE ${OM_SOURCES})

target_compile_definitions(OpenMaster PUBLIC
    OM_VERSION_STRING="${PROJECT_VERSION}"
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(OpenMaster
    PRIVATE
        OpenMasterFonts
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(MSVC)
    target_compile_options(OpenMaster PRIVATE /utf-8)
endif()

#==============================================================================
# Offline tests: run the processor on synthetic audio and check the results.
if(OM_BUILD_TESTS)
    juce_add_console_app(OpenMasterTests PRODUCT_NAME "OpenMasterTests")
    target_sources(OpenMasterTests PRIVATE ${OM_TESTS_FILE} ${OM_SOURCES})
    target_include_directories(OpenMasterTests PRIVATE ${OM_CODE_DIR})
    target_compile_definitions(OpenMasterTests PRIVATE
        OM_VERSION_STRING="${PROJECT_VERSION}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0)
    target_link_libraries(OpenMasterTests PRIVATE
        OpenMasterFonts
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags)
    if(MSVC)
        target_compile_options(OpenMasterTests PRIVATE /utf-8)
    endif()
endif()
