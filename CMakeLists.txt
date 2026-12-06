cmake_minimum_required(VERSION 3.22)

project(MidMaker VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# JUCE 8
add_subdirectory(third_party/JUCE)

# Embedded Spotify Basic Pitch ONNX model
juce_add_binary_data(MidMakerAssets
    SOURCES
        assets/nmp.onnx
)
set_target_properties(MidMakerAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# Core DSP + AI Engine library (shared by Plugin/Standalone and Tests)
add_library(MidMakerCore STATIC
    Source/Model/NoteEvent.h
    Source/Model/MusicTheory.h
    Source/Model/MusicTheory.cpp
    Source/Engine/BasicPitchEngine.h
    Source/Engine/BasicPitchEngine.cpp
    Source/Engine/DrumEngine.h
    Source/Engine/DrumEngine.cpp
    Source/Engine/RealtimePitchTracker.h
    Source/Engine/RealtimePitchTracker.cpp
    Source/Engine/PreviewSynth.h
    Source/Engine/PreviewSynth.cpp
)

target_include_directories(MidMakerCore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/Source
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/include
)

target_link_libraries(MidMakerCore PUBLIC
    MidMakerAssets
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_core
    juce::juce_dsp
)

target_compile_definitions(MidMakerCore PUBLIC
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    ORT_API_MANUAL_INIT=1
    NOMINMAX=1
)

# Standalone + VST3 Plugin
juce_add_plugin(MidMaker
    COMPANY_NAME "MidMakerAudio"
    PLUGIN_MANUFACTURER_CODE MdmK
    PLUGIN_CODE Mdm1
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS Standalone VST3
    PRODUCT_NAME "MidMaker"
    VST3_CATEGORIES "Fx" "Analyzer" "Tools"
)

target_sources(MidMaker PRIVATE
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/UI/MidMakerLookAndFeel.h
    Source/UI/WaveformHeader.h
    Source/UI/WaveformHeader.cpp
    Source/UI/PianoRollComponent.h
    Source/UI/PianoRollComponent.cpp
    Source/UI/ControlSidebar.h
    Source/UI/ControlSidebar.cpp
    Source/UI/CircleOfFifthsComponent.h
    Source/UI/CircleOfFifthsComponent.cpp
    Source/UI/TopToolbar.h
    Source/UI/TopToolbar.cpp
)

target_compile_definitions(MidMaker PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_WINDOWS_MEDIA_FORMAT=1
    ORT_API_MANUAL_INIT=1
    NOMINMAX=1
)

target_link_libraries(MidMaker
    PRIVATE
        MidMakerCore
        juce::juce_audio_utils
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Copy onnxruntime.dll next to Standalone exe and inside VST3 bundle
set(ORT_DLL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/onnxruntime.dll")
set(ORT_SHARED_DLL "${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/lib/onnxruntime_providers_shared.dll")

if(TARGET MidMaker_Standalone)
    add_custom_command(TARGET MidMaker_Standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DLL}" "$<TARGET_FILE_DIR:MidMaker_Standalone>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_SHARED_DLL}" "$<TARGET_FILE_DIR:MidMaker_Standalone>"
    )
endif()

if(TARGET MidMaker_VST3)
    add_custom_command(TARGET MidMaker_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DLL}" "$<TARGET_FILE_DIR:MidMaker_VST3>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_SHARED_DLL}" "$<TARGET_FILE_DIR:MidMaker_VST3>"
    )
endif()

# Automated verification test executable
juce_add_console_app(MidMakerTests PRODUCT_NAME "MidMakerTests")
target_sources(MidMakerTests PRIVATE
    Tests/MidMakerTests.cpp
)
target_link_libraries(MidMakerTests PRIVATE
    MidMakerCore
    juce::juce_recommended_config_flags
)
add_custom_command(TARGET MidMakerTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_DLL}" "$<TARGET_FILE_DIR:MidMakerTests>"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${ORT_SHARED_DLL}" "$<TARGET_FILE_DIR:MidMakerTests>"
)
