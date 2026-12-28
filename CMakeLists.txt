cmake_minimum_required(VERSION 3.21)

# Before project(), which would set it to the version of the SDK
if(NOT DEFINED ENV{MACOSX_DEPLOYMENT_TARGET})
    set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS deployment version")
endif()

project(sfizz
    DESCRIPTION  "SFZ sampler, providing CLAP, VST3, AU, LV2 and Pure Data plugins and a standalone application."
    HOMEPAGE_URL "https://sfztools.github.io/sfizz/"
    LANGUAGES    CXX C
    VERSION      2.0.0
)
set(PROJECT_REPOSITORY "https://github.com/sfztools/sfizz-plugins")
set(PROJECT_AUTHOR     "SFZTools")
set(PROJECT_EMAIL      "paul@ferrand.cc")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

if(APPLE)
    enable_language(OBJC)
    enable_language(OBJCXX)
endif()

# --- Options

include(CMakeDependentOption)

cmake_dependent_option(PLUGIN_AU "Enable the AU plug-in build" ON "APPLE" OFF)
option(PLUGIN_CLAP           "Enable the CLAP plug-in build" ON)
option(PLUGIN_LV2            "Enable the LV2 plug-in build" ON)
option(PLUGIN_LV2_UI         "Enable the user interface of the LV2 plug-in" ON)
option(PLUGIN_LV2_MOD        "Build the LV2 plug-in for MOD devices, without its user interface" OFF)
option(PLUGIN_PUREDATA       "Enable the Pure Data external build" OFF)
option(PLUGIN_VST3           "Enable the VST3 plug-in build" ON)
cmake_dependent_option(SFIZZ_PLUGINS_STANDALONE "Enable the standalone application build" ON "NOT PLUGIN_LV2_MOD" OFF)
option(SFIZZ_USE_SYSTEM_LV2  "Use LV2 headers preinstalled on system" OFF)
option(SFIZZ_USE_SYSTEM_DEPS "Prefer system packages for CPM dependencies" OFF)
option(SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY "Only download dependencies into CPM cache, skip build configuration" OFF)
option(SFIZZ_PLUGINS_TESTS   "Build the tests" OFF)
option(ENABLE_LTO            "Enable Link Time Optimization in the Release builds" ON)

if(PLUGIN_VST3 AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(powerpc|ppc).*")
    message(WARNING "VST3 is not available for this architecture")
    set(PLUGIN_VST3 OFF)
endif()

# What the options need. Everything else tests these, rather than the options.
# The VST3 and AU plug-ins are wrappers around the CLAP one, and the standalone
# application is a host for it
set(SFIZZ_PLUGINS_BUILD_CLAP OFF)
set(SFIZZ_PLUGINS_BUILD_LV2_UI OFF)
set(SFIZZ_PLUGINS_BUILD_EDITOR OFF) # and so Visage
if(PLUGIN_CLAP OR PLUGIN_VST3 OR PLUGIN_AU OR SFIZZ_PLUGINS_STANDALONE)
    set(SFIZZ_PLUGINS_BUILD_CLAP ON)
    if(CMAKE_VERSION VERSION_LESS 3.27)
        message(FATAL_ERROR "The CLAP, VST3 and AU plug-ins and the standalone application need CMake 3.27, because of clap-wrapper")
    endif()
endif()
if(PLUGIN_LV2 AND PLUGIN_LV2_UI AND NOT PLUGIN_LV2_MOD)
    set(SFIZZ_PLUGINS_BUILD_LV2_UI ON)
endif()
if(SFIZZ_PLUGINS_BUILD_CLAP OR SFIZZ_PLUGINS_BUILD_LV2_UI)
    set(SFIZZ_PLUGINS_BUILD_EDITOR ON)
endif()

# --- Build

include(SfizzPluginsConfig)
include(SfizzPluginsDeps)
if(SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
    message(STATUS "Dependencies downloaded; stopping because SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY is ON")
    return()
endif()
include(SfizzPluginsInstall)

add_subdirectory(plugins)

if(SFIZZ_PLUGINS_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Windows installer
if(WIN32)
    configure_file(LICENSE LICENSE.txt COPYONLY)
    configure_file(scripts/innosetup.iss.in innosetup.iss @ONLY)
endif()

# At the end, when all the plugins are known
sfizz_plugins_add_uninstall_target()
sfizz_plugins_show_build_info()
