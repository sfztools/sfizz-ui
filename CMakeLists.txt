cmake_minimum_required(VERSION 3.19)

# Set default Apple deployment targets before project() if not overridden by user/toolchain
if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET AND NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum iOS deployment version")
    elseif(NOT CMAKE_SYSTEM_NAME OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        if(CMAKE_HOST_APPLE)
            set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS deployment version")
        endif()
    endif()
endif()

if(WIN32)
    cmake_policy(SET CMP0091 NEW)
endif()

project(sfizz
    DESCRIPTION  "SFZ sampler, providing CLAP, VST3, AU, LV2 and Pure Data plugins and a standalone application."
    HOMEPAGE_URL "https://sfztools.github.io/sfizz/"
    LANGUAGES    CXX C
    VERSION      2.0.0
)
set(PROJECT_REPOSITORY "https://github.com/sfztools/sfizz-ui")
set(PROJECT_AUTHOR     "SFZTools")
set(PROJECT_EMAIL      "paul@ferrand.cc")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(BuildType)
include(OptionEx)

option_ex(PLUGIN_AU                "Enable AU plug-in build" APPLE)
option_ex(PLUGIN_CLAP              "Enable CLAP plug-in build" ON)
option_ex(PLUGIN_LV2               "Enable LV2 plug-in build" ON)
option_ex(PLUGIN_LV2_UI            "Enable LV2 plug-in user interface" ON)
option_ex(PLUGIN_LV2_MOD           "Only describe what is useful to MOD devices in the LV2 plug-in" OFF)
option_ex(PLUGIN_PUREDATA          "Enable Puredata plug-in build" OFF)
option_ex(PLUGIN_VST3              "Enable VST3 plug-in build" ON)
option_ex(SFIZZ_UI_STANDALONE      "Enable the standalone application" ON)
option_ex(SFIZZ_USE_SYSTEM_LV2     "Use LV2 headers preinstalled on system" OFF)
option_ex(SFIZZ_USE_SYSTEM_DEPS    "Prefer system packages for CPM dependencies" OFF)
option_ex(SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY "Only download dependencies into CPM cache, skip build configuration" OFF)
option_ex(SFIZZ_UI_TESTS           "Build the tests" OFF)
option_ex(ENABLE_LTO               "Enable Link Time Optimization" ON)

if(PLUGIN_AU AND NOT APPLE)
    message(WARNING "Audio Unit is available only for macOS builds")
    set(PLUGIN_AU OFF)
endif()
if(PLUGIN_VST3 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(powerpc|ppc).*")
    message(WARNING "VST3 is not available for this architecture")
    set(PLUGIN_VST3 OFF)
endif()
# The VST3 and AU plug-ins are wrappers around the CLAP one, and the standalone
# application is a host for it
if(PLUGIN_CLAP OR PLUGIN_VST3 OR PLUGIN_AU OR SFIZZ_UI_STANDALONE)
    set(SFIZZ_UI_BUILD_CLAP ON)
else()
    set(SFIZZ_UI_BUILD_CLAP OFF)
endif()

if(APPLE AND SFIZZ_UI_BUILD_CLAP)
    # clap-wrapper enables these in its directory, but then they are used in all of them
    enable_language(OBJC)
    enable_language(OBJCXX)
endif()

# This is useful with some IDE like QtCreator to avoid them to create additional virtual directories
option_ex(SFIZZ_CMAKE_USE_EMPTY_SOURCE_GROUPS "Use CMake source_group by passing empty name" OFF)

set(MIDI_CC_COUNT 512 CACHE STRING "Maximum amount of Control Change Messages")

if(PLUGIN_LV2 AND SFIZZ_SNDFILE_STATIC)
    set(LV2_PLUGIN_SPDX_LICENSE_ID "LGPL-3.0-only")
endif()

# Set Windows compatibility level to 10
if(WIN32)
    add_compile_definitions(_WIN32_WINNT=0x0A00)
endif()

include(SfizzUiConfig)
include(CheckIPO)
include(SfizzUiDeps)
if(SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
    message(STATUS "Dependencies downloaded; stopping because SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY is ON")
    return()
endif()
include(BundleDylibs)

add_subdirectory(plugins)

if(SFIZZ_UI_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Windows installer
if(WIN32)
    include(VSTConfig)
    configure_file(${PROJECT_SOURCE_DIR}/scripts/innosetup.iss.in
        ${PROJECT_BINARY_DIR}/innosetup.iss @ONLY)
endif()

# Leave this at the end so that the vst/lv2 directories are registered
if(NOT MSVC)
    include(PluginsUninstall)
endif()

sfizz_ui_show_build_info()
