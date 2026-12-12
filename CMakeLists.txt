cmake_minimum_required(VERSION 3.22)

# macOS: one universal binary for Apple Silicon and Intel. Must be set before project().
# JUCE 8 runs on macOS 10.11 and later; current Xcode cannot target below 10.13.
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

project(DawCam VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

# Off by default: the VST3 stays in the build tree until someone installs it on purpose.
# Turn on with -DDAWCAM_COPY_AFTER_BUILD=ON to copy into the system VST3 folder.
option(DAWCAM_COPY_AFTER_BUILD "Install plugins to the system after building" OFF)
option(DAWCAM_BUILD_TESTS "Build the DawCamTests console app" ON)

# AU exists only on macOS. AAX is EXPERIMENTAL on both platforms: built with the AAX SDK
# bundled in JUCE 8, never tested in Pro Tools. Release Pro Tools only loads PACE-signed AAX
# plugins; this build is unsigned, so it loads only in Pro Tools Developer.
if(APPLE)
    set(DAWCAM_FORMATS VST3 AU AAX Standalone)
else()
    set(DAWCAM_FORMATS VST3 AAX Standalone)
endif()

juce_add_plugin(DawCam
    COMPANY_NAME "AlienMind"
    PLUGIN_MANUFACTURER_CODE Jlpz
    PLUGIN_CODE Dcam
    FORMATS ${DAWCAM_FORMATS}
    PRODUCT_NAME "DawCam"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    # The editor opens the camera, so the Standalone needs no microphone prompt on macOS,
    # but it does need camera access there.
    CAMERA_PERMISSION_ENABLED TRUE
    CAMERA_PERMISSION_TEXT "DawCam shows and records your webcam."
    COPY_PLUGIN_AFTER_BUILD ${DAWCAM_COPY_AFTER_BUILD}
    VST3_CATEGORIES "Fx"
    AAX_CATEGORY Effect
)

# Shared by the plugin and the test app. Nothing here depends on AudioProcessor.
set(DAWCAM_CORE_SOURCES
    Source/AudioCapture.cpp
    Source/Recorder.cpp
    Source/VideoCapture.cpp
    Source/TakeFiles.cpp
    Source/Muxer.cpp
)

target_sources(DawCam PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    ${DAWCAM_CORE_SOURCES}
)

target_compile_definitions(DawCam PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    DAWCAM_VERSION="${PROJECT_VERSION}"
)

# The About panel's logo: a 640 px copy of doc/logo.jpg, small enough to embed.
juce_add_binary_data(DawCamData SOURCES resources/about_logo.jpg)

target_link_libraries(DawCam
    PRIVATE
        DawCamData
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# Media Foundation: camera capture (capture engine, frames on a D3D11 device) and H.264 MP4
# encoding (sink writer).
if(WIN32)
    target_link_libraries(DawCam PRIVATE mfplat mf mfreadwrite mfuuid ole32 d3d11)
endif()

if(DAWCAM_BUILD_TESTS)
    juce_add_console_app(DawCamTests PRODUCT_NAME "DawCamTests")
    target_sources(DawCamTests PRIVATE tests/DawCamTests.cpp ${DAWCAM_CORE_SOURCES})
    target_include_directories(DawCamTests PRIVATE Source)
    target_compile_definitions(DawCamTests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        DAWCAM_VERSION="${PROJECT_VERSION}"
    )
    target_link_libraries(DawCamTests
        PRIVATE
            juce::juce_audio_formats
            juce::juce_gui_basics
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )
    if(WIN32)
        target_link_libraries(DawCamTests PRIVATE mfplat mf mfreadwrite mfuuid ole32 d3d11)
    endif()
endif()
