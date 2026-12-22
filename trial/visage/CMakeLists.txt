cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS deployment version")
endif()

project(sfizz_visage_trial VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "MSVC runtime")
set(ABSL_MSVC_STATIC_RUNTIME ON CACHE BOOL "Abseil ignores CMAKE_MSVC_RUNTIME_LIBRARY")

include("${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/CPM.cmake")

CPMAddPackage(
    NAME sfizz
    GITHUB_REPOSITORY sfztools/sfizz
    GIT_TAG 8f58bd979305f454989c9c783c6ec0a21fe8dc41 # same as cmake/SfizzUiDeps.cmake
    EXCLUDE_FROM_ALL YES
    SYSTEM YES
    OPTIONS
        "SFIZZ_JACK OFF"
        "SFIZZ_RENDER OFF"
        "SFIZZ_SHARED OFF"
        "SFIZZ_STATIC ON"
        "SFIZZ_TESTS OFF"
        "SFIZZ_BENCHMARKS OFF"
        "SFIZZ_DEMOS OFF"
        "SFIZZ_DEVTOOLS OFF"
        "SFIZZ_INSTALL OFF"
)
# Declared before Visage, which would fetch it from gitlab.freedesktop.org
include(FetchContent)
FetchContent_Declare(freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG 3bd82b5f543bc84ccf2b1d0cdb63b95218099ee6 # VER-2-14-1
    EXCLUDE_FROM_ALL
)
CPMAddPackage(
    NAME visage
    GITHUB_REPOSITORY VitalAudio/visage
    GIT_TAG c4b9f297693f1241c12312f4d3121c1c4b4017c5 # main, 2026-12-02
    EXCLUDE_FROM_ALL YES
    SYSTEM YES
    OPTIONS
        "VISAGE_BUILD_EXAMPLES OFF"
        "VISAGE_BUILD_TESTS OFF"
        "VISAGE_WAYLAND OFF" # plugin windows are always X11 windows on Linux
)
CPMAddPackage(NAME clap GITHUB_REPOSITORY free-audio/clap GIT_TAG 195b42a004144fab0b3cf95e9c067187d15365b7 # 1.2.10
    EXCLUDE_FROM_ALL YES SYSTEM YES)
CPMAddPackage(NAME clap-helpers GITHUB_REPOSITORY free-audio/clap-helpers GIT_TAG a380c978f429103e08afc1d17e9efbf3e3c96ee2
    EXCLUDE_FROM_ALL YES SYSTEM YES)
CPMAddPackage(NAME lv2 GITHUB_REPOSITORY lv2/lv2 GIT_TAG v1.18.10 DOWNLOAD_ONLY YES)

# UI, shared by both plugins
set(TRIAL_RESOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-Medium.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-SemiBold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/logo.png"
)
add_embedded_resources(trial_resources "trial_resources.h" "resources" "${TRIAL_RESOURCES}")
add_library(trial_editor STATIC src/Editor.cpp src/Editor.h src/Parameters.h)
target_link_libraries(trial_editor PRIVATE visage trial_resources)

function(trial_set_output target name directory)
    set_target_properties(${target} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${name}"
        LIBRARY_OUTPUT_DIRECTORY "${directory}$<0:>")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc "LINKER:--exclude-libs,ALL" "LINKER:--no-undefined")
    endif()
endfunction()

# CLAP
add_library(trial_clap MODULE src/ClapPlugin.cpp src/TrialSynth.h)
target_link_libraries(trial_clap PRIVATE trial_editor sfizz::sfizz clap clap-helpers)
trial_set_output(trial_clap "sfizz-visage-trial" "${CMAKE_BINARY_DIR}/dist")
set_target_properties(trial_clap PROPERTIES SUFFIX ".clap")
if(APPLE)
    set_target_properties(trial_clap PROPERTIES
        BUNDLE TRUE
        BUNDLE_EXTENSION clap
        MACOSX_BUNDLE_GUI_IDENTIFIER "tools.sfz.sfizz.visage-trial"
        MACOSX_BUNDLE_BUNDLE_NAME "sfizz Visage trial"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
endif()

# LV2
if(WIN32)
    set(TRIAL_LV2_UI_TYPE WindowsUI)
elseif(APPLE)
    set(TRIAL_LV2_UI_TYPE CocoaUI)
else()
    set(TRIAL_LV2_UI_TYPE X11UI)
endif()
set(TRIAL_LV2_DIR "${CMAKE_BINARY_DIR}/dist/sfizz-visage-trial.lv2")
configure_file(lv2/manifest.ttl.in "${TRIAL_LV2_DIR}/manifest.ttl" @ONLY)
configure_file(lv2/trial.ttl "${TRIAL_LV2_DIR}/trial.ttl" COPYONLY)
add_library(trial_lv2 MODULE src/Lv2Plugin.cpp src/Lv2Ports.h src/TrialSynth.h)
target_link_libraries(trial_lv2 PRIVATE sfizz::sfizz)
target_include_directories(trial_lv2 SYSTEM PRIVATE "${lv2_SOURCE_DIR}/include")
trial_set_output(trial_lv2 "trial" "${TRIAL_LV2_DIR}")
add_library(trial_lv2_ui MODULE src/Lv2Ui.cpp src/Lv2Ports.h)
target_link_libraries(trial_lv2_ui PRIVATE trial_editor)
target_include_directories(trial_lv2_ui SYSTEM PRIVATE "${lv2_SOURCE_DIR}/include")
trial_set_output(trial_lv2_ui "trial_ui" "${TRIAL_LV2_DIR}")
