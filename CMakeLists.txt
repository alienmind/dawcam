cmake_minimum_required(VERSION 3.22)

# macOS: one universal binary for Apple Silicon and Intel. Must be set before project().
# JUCE 8 runs on macOS 10.11 and later; current Xcode cannot target below 10.13.
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")

project(DawCam VERSION 0.7.0 LANGUAGES CXX)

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
    Source/SessionLog.cpp
)

# The take editor's engine: decode, draw, encode, match audio. Used by DawCamEditor and the tests.
set(DAWCAM_EDIT_SOURCES
    Source/Edit/EditModel.cpp
    Source/Edit/AudioAlign.cpp
    Source/Edit/MediaIO.cpp
    Source/Edit/EditRender.cpp
    Source/Edit/TakeLibrary.cpp
)

target_sources(DawCam PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Theme.cpp
    ${DAWCAM_CORE_SOURCES}
)

target_compile_definitions(DawCam PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    DAWCAM_VERSION="${PROJECT_VERSION}"
)

# The About panel's logo (a 640 px copy of doc/logo.jpg, small enough to embed), the icon and the
# fonts of the interface. Used by the plugin and DawCam Editor through Source/Theme.cpp.
juce_add_binary_data(DawCamData SOURCES
    resources/about_logo.jpg
    resources/dawcam_icon.svg
    resources/fonts/Inter-Regular.ttf
    resources/fonts/Inter-SemiBold.ttf
    resources/fonts/Inter-Bold.ttf
)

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

# DawCam Editor: titles, a picture, fades and a swapped sound for a finished take. Its own
# process, so decoding and re-encoding never run inside the DAW. Windows only (Media Foundation).
if(WIN32)
    juce_add_gui_app(DawCamEditor
        PRODUCT_NAME "DawCam Editor"
        COMPANY_NAME "AlienMind"
    )
    target_sources(DawCamEditor PRIVATE
        Editor/Main.cpp
        Editor/EditorComponent.cpp
        Editor/FramePlayer.cpp
        Editor/TakesComponent.cpp
        Source/Muxer.cpp
        Source/Theme.cpp
        ${DAWCAM_EDIT_SOURCES}
    )
    target_include_directories(DawCamEditor PRIVATE Source)
    target_compile_definitions(DawCamEditor PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="DawCam Editor"
        JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
        DAWCAM_VERSION="${PROJECT_VERSION}"
    )
    target_link_libraries(DawCamEditor
        PRIVATE
            DawCamData
            juce::juce_gui_basics
            juce::juce_audio_formats
            juce::juce_dsp
            mfplat mf mfreadwrite mfuuid ole32 propsys
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags
    )

    # The plugin starts the editor from its own bundle (VST3, AAX) or folder (Standalone), so
    # every package that carries the plugin carries the editor too.
    foreach(format_target DawCam_VST3 DawCam_AAX)
        if(TARGET ${format_target})
            add_dependencies(${format_target} DawCamEditor)
            add_custom_command(TARGET ${format_target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${format_target}>/../Resources"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:DawCamEditor>"
                        "$<TARGET_FILE_DIR:${format_target}>/../Resources/"
                VERBATIM)
        endif()
    endforeach()
    if(TARGET DawCam_Standalone)
        add_dependencies(DawCam_Standalone DawCamEditor)
        add_custom_command(TARGET DawCam_Standalone POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:DawCamEditor>" "$<TARGET_FILE_DIR:DawCam_Standalone>/"
            VERBATIM)
    endif()
endif()

if(DAWCAM_BUILD_TESTS)
    juce_add_console_app(DawCamTests PRODUCT_NAME "DawCamTests")
    target_sources(DawCamTests PRIVATE tests/DawCamTests.cpp ${DAWCAM_CORE_SOURCES} ${DAWCAM_EDIT_SOURCES})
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
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
    )
    if(WIN32)
        target_link_libraries(DawCamTests PRIVATE mfplat mf mfreadwrite mfuuid ole32 d3d11)
    endif()

    # Draws the windows to PNG files, with fakes for the camera and the session log, so no
    # device is opened. Windows only, like DawCam Editor.
    if(WIN32)
        juce_add_console_app(DawCamSnapshot PRODUCT_NAME "DawCamSnapshot")
        target_sources(DawCamSnapshot PRIVATE
            tests/DawCamSnapshot.cpp
            tests/SnapshotFakes.cpp   # in place of VideoCapture.cpp and SessionLog.cpp
            Editor/EditorComponent.cpp
            Editor/FramePlayer.cpp
            Editor/TakesComponent.cpp
            Source/PluginProcessor.cpp
            Source/PluginEditor.cpp
            Source/Theme.cpp
            Source/AudioCapture.cpp
            Source/Recorder.cpp
            Source/TakeFiles.cpp
            Source/Muxer.cpp
            ${DAWCAM_EDIT_SOURCES}
        )
        target_include_directories(DawCamSnapshot PRIVATE Source)
        target_compile_definitions(DawCamSnapshot PRIVATE
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_MODAL_LOOPS_PERMITTED=1
            JucePlugin_Name="DawCam"
            DAWCAM_VERSION="${PROJECT_VERSION}"
        )
        target_link_libraries(DawCamSnapshot
            PRIVATE
                DawCamData
                juce::juce_audio_utils
                juce::juce_audio_formats
                juce::juce_dsp
                mfplat mf mfreadwrite mfuuid ole32 propsys
            PUBLIC
                juce::juce_recommended_config_flags
                juce::juce_recommended_warning_flags
        )
    endif()
endif()
