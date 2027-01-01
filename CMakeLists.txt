cmake_minimum_required (VERSION 3.22)
project (CCK-Drum VERSION 1.0.0 LANGUAGES C CXX)

set (CMAKE_C_STANDARD 11)
set (CMAKE_C_STANDARD_REQUIRED ON)
set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

# Universal Binary: Intel (x86_64) + Apple Silicon (arm64), macOS 26.
# Only applied on Apple builds; harmless elsewhere.
if (APPLE)
    set (CMAKE_OSX_ARCHITECTURES "x86_64;arm64" CACHE STRING "" FORCE)
    set (CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "" FORCE)
endif()

include (FetchContent)
FetchContent_Declare (
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
)
FetchContent_MakeAvailable (JUCE)

# CCK-Drum v1 (2027-01-01): drum tone processor — ATTACK / BODY /
# TAIL transient shaping + Drum Buss-style drive (SOFT / MEDIUM /
# HARD) + DRY/WET + CLIP limiter. Manufacturer code CCKP is shared
# with CCK-Waveform on purpose (same author); the plugin code CDRM
# is new, so the DAW sees a different plug-in.
juce_add_plugin (CCK-Drum
    PRODUCT_NAME "CCK-Drum"
    COMPANY_NAME "CCK-Drum"
    PLUGIN_MANUFACTURER_CODE CCKP
    PLUGIN_CODE CDRM
    FORMATS AU VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx
    AU_MAIN_TYPE kAudioUnitType_Effect
    DESCRIPTION "Drum Tone Processor — transient shaper with Drum Buss-style drive"
)

# Generate JuceHeader.h — required because PluginProcessor.h /
# PluginEditor.h #include <JuceHeader.h>. Without this call JUCE 8
# CMake does not create it (this was the v1 CCK-PAZ build failure).
juce_generate_juce_header (CCK-Drum)

target_sources (CCK-Drum PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
)

target_compile_definitions (CCK-Drum PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JucePlugin_Name="CCK-Drum"
    JucePlugin_Desc="Drum Tone Processor — transient shaper with Drum Buss-style drive"
    JucePlugin_Manufacturer="CCK-Drum"
    JucePlugin_ManufacturerCode=0x43434b50
    JucePlugin_PluginCode=0x4344524d
)

target_link_libraries (CCK-Drum PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
