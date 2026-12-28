# Compiler settings, common to all the targets

include(CheckIPOSupported)

get_property(_is_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT CMAKE_BUILD_TYPE AND NOT _is_multi_config)
    message(STATUS "Setting build type to 'RelWithDebInfo' as none was specified.")
    set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "Choose the type of build." FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_SKIP_INSTALL_ALL_DEPENDENCY TRUE)

# Static, so that the plugins run without installing the runtime of Visual C++
if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
# Abseil ignores the variable above, and has its own option
if(MSVC)
    if(CMAKE_MSVC_RUNTIME_LIBRARY MATCHES "DLL")
        set(ABSL_MSVC_STATIC_RUNTIME OFF CACHE BOOL "" FORCE)
    else()
        set(ABSL_MSVC_STATIC_RUNTIME ON CACHE BOOL "" FORCE)
    endif()
endif()

if(MSVC)
    add_compile_options("$<$<COMPILE_LANGUAGE:C,CXX>:/utf-8;/Zc:__cplusplus>")
endif()

# Enable the warnings for the given targets, or without any, for the ones which the current
# directory adds after the call. The dependencies don't get them, since we don't fix theirs.
function(sfizz_plugins_enable_warnings)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        return()
    endif()
    set(_flags "$<$<COMPILE_LANGUAGE:C,CXX>:-Wall;-Wextra;-Wno-multichar;-Werror=return-type>")
    if(ARGC EQUAL 0)
        add_compile_options("${_flags}")
    endif()
    foreach(_target ${ARGN})
        target_compile_options(${_target} PRIVATE "${_flags}")
    endforeach()
endfunction()

if(WIN32)
    # Windows 10, the math constants, and no min/max macros
    add_compile_definitions(_WIN32_WINNT=0x0A00 _USE_MATH_DEFINES NOMINMAX)
endif()

# If we build with Clang, optionally use libc++, which is always used on Apple OS
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT APPLE)
    option(USE_LIBCPP "Use libc++ with clang" OFF)
    if(USE_LIBCPP)
        add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-stdlib=libc++>")
        add_link_options(-stdlib=libc++)
    endif()
endif()

# --- Architecture

# CMAKE_SYSTEM_PROCESSOR is the one of the host with Visual Studio
if(MSVC)
    set(PROJECT_SYSTEM_PROCESSOR "${MSVC_CXX_ARCHITECTURE_ID}")
elseif(APPLE AND CMAKE_OSX_ARCHITECTURES)
    set(PROJECT_SYSTEM_PROCESSOR "${CMAKE_OSX_ARCHITECTURES}")
else()
    set(PROJECT_SYSTEM_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
endif()

# Folder of the binary in the VST3 bundle. macOS has another layout.
if(WIN32)
    string(TOLOWER "${PROJECT_SYSTEM_PROCESSOR}" _arch)
    if(_arch MATCHES "^(x64|amd64|x86_64)$")
        set(VST3_PACKAGE_ARCHITECTURE "x86_64-win")
    else()
        set(VST3_PACKAGE_ARCHITECTURE "${_arch}-win") # arm64 and arm64ec
    endif()
else()
    # The hosts look for the name which `uname -m` gives, such as i686
    set(VST3_PACKAGE_ARCHITECTURE "${PROJECT_SYSTEM_PROCESSOR}-linux")
endif()

# --- Properties of the plugins

set(SFIZZ_PLUGINS_LTO OFF)
if(ENABLE_LTO AND NOT CMAKE_SYSTEM_PROCESSOR STREQUAL "armv7l")
    check_ipo_supported(RESULT SFIZZ_PLUGINS_LTO OUTPUT _output)
    if(NOT SFIZZ_PLUGINS_LTO)
        message(WARNING "LTO is not available: ${_output}")
    endif()
endif()

# How a plugin or a program is linked. The optional argument is the version
# script with the symbols which it exports on Linux.
function(sfizz_plugins_set_link_options TARGET)
    if(SFIZZ_PLUGINS_LTO)
        set_target_properties("${TARGET}" PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    endif()
    if(MINGW)
        target_link_options("${TARGET}" PRIVATE -static)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        # Static, as the host may have loaded another version of the library, and
        # without the X11 libraries which CMake adds and nothing uses
        target_link_options("${TARGET}" PRIVATE -static-libstdc++ -static-libgcc -Wl,--as-needed)
        if(ARGC GREATER 1)
            target_link_options("${TARGET}" PRIVATE "-Wl,--version-script=${ARGV1}")
            set_property(TARGET "${TARGET}" APPEND PROPERTY LINK_DEPENDS "${ARGV1}")
        endif()
    endif()
endfunction()

function(sfizz_plugins_show_build_info)
    if(PROJECT_IS_TOP_LEVEL)
        message(STATUS "
Project name:                  ${PROJECT_NAME}
C++ standard version:          ${CMAKE_CXX_STANDARD} (17 for the LV2 plugin)
Build type:                    ${CMAKE_BUILD_TYPE}${CMAKE_CONFIGURATION_TYPES}
Build processor:               ${PROJECT_SYSTEM_PROCESSOR}
Build using LTO:               ${SFIZZ_PLUGINS_LTO} (only in Release)

Build AU plug-in:              ${PLUGIN_AU}
Build CLAP plug-in:            ${PLUGIN_CLAP}
Build LV2 plug-in:             ${PLUGIN_LV2} (for MOD devices: ${PLUGIN_LV2_MOD})
Build LV2 user interface:      ${SFIZZ_PLUGINS_BUILD_LV2_UI}
Build Pure Data plug-in:       ${PLUGIN_PUREDATA}
Build VST3 plug-in:            ${PLUGIN_VST3}
Build standalone application:  ${SFIZZ_PLUGINS_STANDALONE}
Build the tests:               ${SFIZZ_PLUGINS_TESTS}

Use system lv2:                ${SFIZZ_USE_SYSTEM_LV2}
Use system dependencies:       ${SFIZZ_USE_SYSTEM_DEPS}

Install prefix:                ${CMAKE_INSTALL_PREFIX}
")
    endif()
endfunction()
