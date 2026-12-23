include(CMakeDependentOption)
include(CheckCCompilerFlag)
include(CheckCXXCompilerFlag)
include(GNUInstallDirs)
include(GNUWarnings)

set(CMAKE_CXX_STANDARD 17 CACHE STRING "C++ standard to be used")
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT DEFINED CMAKE_CXX_EXTENSIONS)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()
if(NOT DEFINED CMAKE_C_STANDARD)
    set(CMAKE_C_STANDARD 99)
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_SKIP_INSTALL_ALL_DEPENDENCY TRUE)

if(PROJECT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(PROJECT_IS_MAIN TRUE)
else()
    set(PROJECT_IS_MAIN FALSE)
endif()

# Process sources as UTF-8
if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
endif()

# Define the math constants everywhere and avoid min/max macros
if(WIN32)
    add_compile_definitions(_USE_MATH_DEFINES NOMINMAX)
endif()

# The variable CMAKE_SYSTEM_PROCESSOR is incorrect on Visual Studio
if(NOT PROJECT_SYSTEM_PROCESSOR)
    if(MSVC AND MSVC_CXX_ARCHITECTURE_ID)
        set(PROJECT_SYSTEM_PROCESSOR "${MSVC_CXX_ARCHITECTURE_ID}")
    elseif(APPLE AND CMAKE_OSX_ARCHITECTURES)
        string(JOIN ";" PROJECT_SYSTEM_PROCESSOR ${CMAKE_OSX_ARCHITECTURES})
    else()
        set(PROJECT_SYSTEM_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
endif()

# Add required flags for the builds
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    gw_warn(-Wall -Wextra -Wno-multichar -Werror=return-type)
elseif(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/Zc:__cplusplus>)
endif()

# If we build with Clang, optionally use libc++. Enabled by default on Apple OS.
cmake_dependent_option(USE_LIBCPP "Use libc++ with clang" "${APPLE}"
    "CMAKE_CXX_COMPILER_ID MATCHES Clang" OFF)
if(USE_LIBCPP AND NOT APPLE)
    add_compile_options(-stdlib=libc++)
    add_link_options(-stdlib=libc++)
endif()

# Find the macOS frameworks used by the plugins and the tests
if(APPLE)
    find_library(APPLE_AUDIOTOOLBOX_LIBRARY   "AudioToolbox"   REQUIRED)
    find_library(APPLE_COCOA_LIBRARY          "Cocoa"          REQUIRED)
    find_library(APPLE_COREFOUNDATION_LIBRARY "CoreFoundation" REQUIRED)
    find_library(APPLE_FOUNDATION_LIBRARY     "Foundation"     REQUIRED)
endif()

function(sfizz_ui_show_build_info)
    if(PROJECT_IS_MAIN)
        message(STATUS "
Project name:                  ${PROJECT_NAME}
C++ standard version:          ${CMAKE_CXX_STANDARD}
Build type:                    ${CMAKE_BUILD_TYPE}
Build processor:               ${PROJECT_SYSTEM_PROCESSOR}
Build using LTO:               ${ENABLE_LTO}

Build AU plug-in:              ${PLUGIN_AU}
Build CLAP plug-in:            ${PLUGIN_CLAP}
Build LV2 plug-in:             ${PLUGIN_LV2}
Build LV2 user interface:      ${PLUGIN_LV2_UI}
Build Pure Data plug-in:       ${PLUGIN_PUREDATA}
Build VST3 plug-in:            ${PLUGIN_VST3}
Build standalone application:  ${SFIZZ_UI_STANDALONE}

Use system lv2:                ${SFIZZ_USE_SYSTEM_LV2}
Use system dependencies:       ${SFIZZ_USE_SYSTEM_DEPS}

Install prefix:                ${CMAKE_INSTALL_PREFIX}
")
    endif()
endfunction()
