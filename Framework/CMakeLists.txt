# MySynth JUCE adapter
#
# This is intentionally a small build description. Product packaging, CI,
# CLAP, benchmarks, test frameworks and optional UI tooling can be added by
# projects that extend the default platform.

set(MYSYNTH_TARGET MySynth)
set(MYSYNTH_FORMATS Standalone VST3)

if(APPLE)
    list(APPEND MYSYNTH_FORMATS AU)
endif()

# JUCE is vendored with the platform so the template has no submodules.
add_subdirectory(JUCE)

juce_add_plugin(${MYSYNTH_TARGET}
    VERSION 1.0.0
    COMPANY_NAME "nash.audio"
    BUNDLE_ID "com.audio.nash.mysynth"
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE NASH
    PLUGIN_CODE MySy
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    FORMATS ${MYSYNTH_FORMATS}
    PRODUCT_NAME "MySynth")

# The supplied VS/Xcode projects compile PluginProcessor.cpp directly. It
# includes the student .cpp files so every supported IDE uses precisely
# the same DSP source boundary without needing to regenerate project files.
set(MYSYNTH_SOURCES
    source/PluginEditor.h
    source/PluginProcessor.cpp
    source/PluginProcessor.h
    source/AnalysisComponent.h
    include/StandaloneHarness.h
    ../Source/SynthPlugin.h
    ../Source/SynthExtra.h
    ../Source/SynthNote.h
    source/SynthesiserAdapter.h
    source/SequencePlayer.h
    source/BachAutomation.h)

# This subdirectory changes Debug optimisation flags only for PluginEditor.cpp.
# It deliberately does not link JUCE module targets, because those targets also
# inject their implementation sources into consumers.
add_subdirectory(Optimized)

target_sources(${MYSYNTH_TARGET} PRIVATE
    ${MYSYNTH_SOURCES}
    $<TARGET_OBJECTS:MySynthHarness>)

target_include_directories(${MYSYNTH_TARGET}
    PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}/../Source")

target_compile_definitions(${MYSYNTH_TARGET}
    PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    PRODUCT_NAME_WITHOUT_VERSION="MySynth")

target_link_libraries(${MYSYNTH_TARGET}
    PRIVATE
    juce::juce_audio_formats
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

target_compile_features(${MYSYNTH_TARGET} PRIVATE cxx_std_17)

# Keep final products together; CMake's own intermediates remain beneath
# Build/CMake as selected by CMakePresets.json.
# Preserve JUCE's VST3 output layout: its packaging and manifest commands use
# that layout, including platform-specific bundle subdirectories.
foreach(target
        ${MYSYNTH_TARGET}
        ${MYSYNTH_TARGET}_Standalone
        ${MYSYNTH_TARGET}_AU)
    if(TARGET ${target})
        set_target_properties(${target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/Build/Products/$<CONFIG>"
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/Build/Products/$<CONFIG>"
            ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/Build/Products/$<CONFIG>")
    endif()
endforeach()

option(MYSYNTH_BUILD_TESTS "Build the instrument and lesson regression checks" OFF)
if(MYSYNTH_BUILD_TESTS)
    enable_testing()
    add_executable(MySynthRegression ../Tests/Regression.cpp)
    target_link_libraries(MySynthRegression PRIVATE MySynth)
    target_include_directories(MySynthRegression PRIVATE source include JUCE/modules)
    target_compile_features(MySynthRegression PRIVATE cxx_std_17)
    add_test(NAME MySynthRegression COMMAND MySynthRegression "${CMAKE_SOURCE_DIR}")
endif()
