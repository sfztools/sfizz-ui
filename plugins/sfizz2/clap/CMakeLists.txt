include(VSTConfig)

set(SFIZZ2_CLAP_DIR "${PROJECT_BINARY_DIR}/sfizz-2")
file(MAKE_DIRECTORY "${SFIZZ2_CLAP_DIR}")

# --- Dependencies

# clap-wrapper changes this one if it is not set
if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

set(CLAP_SDK_ROOT "${clap_SOURCE_DIR}")
set(VST3_SDK_ROOT "${vst3sdk_SOURCE_DIR}")
set(AUDIOUNIT_SDK_ROOT "${AudioUnitSDK_SOURCE_DIR}")
# It keeps the first one in the cache, even after a change of version or patches
set(CLAP_WRAPPER_CMAKE_CURRENT_SOURCE_DIR "${clap-wrapper_SOURCE_DIR}" CACHE STRING "" FORCE)
add_subdirectory("${clap-wrapper_SOURCE_DIR}" clap-wrapper EXCLUDE_FROM_ALL)
if(NOT MSVC)
    # New compilers find new warnings
    target_compile_options(clap-wrapper-compile-options INTERFACE -Wno-error)
endif()

# --- Plugin

add_library(sfizz2_clap_core STATIC EXCLUDE_FROM_ALL
    ClapPlugin.cpp
    ClapPlugin.h
    Factory.cpp
    Format.h
    Ids.h
    Parameters.cpp
    Parameters.h
    PresetDiscovery.cpp
    PresetDiscovery.h
    Session.cpp
    Session.h
    Worker.h
)
set_target_properties(sfizz2_clap_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)
target_include_directories(sfizz2_clap_core SYSTEM PRIVATE
    "${clap-helpers_SOURCE_DIR}/include"
    "${clap-wrapper_SOURCE_DIR}/include"
)
target_link_libraries(sfizz2_clap_core
    PUBLIC
        sfizz2::core
        clap
    PRIVATE
        sfizz2::ui
)
target_compile_definitions(sfizz2_clap_core PRIVATE
    "SFIZZ2_VERSION=\"2.0.0\""
    "SFIZZ2_EMAIL=\"${PROJECT_EMAIL}\""
)

make_clapfirst_plugins(
    TARGET_NAME sfizz2
    IMPL_TARGET sfizz2_clap_core
    OUTPUT_NAME "sfizz"
    ENTRY_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Entry.cpp"
    BUNDLE_IDENTIFIER "tools.sfz.sfizz"
    BUNDLE_VERSION "2.0.0"
    ASSET_OUTPUT_DIRECTORY "${SFIZZ2_CLAP_DIR}"
    PLUGIN_FORMATS CLAP VST3 AUV2
)

set(SFIZZ2_CLAP_FORMATS clap vst3)
if(APPLE)
    list(APPEND SFIZZ2_CLAP_FORMATS auv2)
endif()
target_compile_definitions(sfizz2_clap PRIVATE SFIZZ2_FORMAT=kClapFormat)
target_compile_definitions(sfizz2_vst3 PRIVATE SFIZZ2_FORMAT=kVst3Format)
if(APPLE)
    target_compile_definitions(sfizz2_auv2 PRIVATE SFIZZ2_FORMAT=kAuFormat)
endif()

# 32-bit Windows decorates the names of the exported functions without this
if(WIN32)
    target_sources(sfizz2_vst3 PRIVATE "${PROJECT_SOURCE_DIR}/plugins/vst/vst3.def")
endif()

# The same place whatever the generator and the configuration
if(APPLE)
    set(_vst3_dir "${SFIZZ2_CLAP_DIR}")
elseif(WIN32)
    set(_vst3_dir "${SFIZZ2_CLAP_DIR}/sfizz.vst3/Contents/${VST3_PACKAGE_ARCHITECTURE}-win")
else()
    set(_vst3_dir "${SFIZZ2_CLAP_DIR}/sfizz.vst3/Contents/${CMAKE_SYSTEM_PROCESSOR}-linux")
endif()
foreach(_format ${SFIZZ2_CLAP_FORMATS})
    set(_target sfizz2_${_format})
    set(_dir "${SFIZZ2_CLAP_DIR}")
    if(_format STREQUAL "vst3")
        set(_dir "${_vst3_dir}")
    endif()
    set_target_properties(${_target} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        LIBRARY_OUTPUT_DIRECTORY "${_dir}")
    # No generator expression, because clap-wrapper runs commands in this directory
    foreach(_config Debug Release ${CMAKE_BUILD_TYPE} ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER "${_config}" _config)
        set_property(TARGET ${_target} PROPERTY LIBRARY_OUTPUT_DIRECTORY_${_config} "${_dir}")
    endforeach()
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(_version_script "${CMAKE_CURRENT_SOURCE_DIR}/plugin.version")
        target_link_options(${_target} PRIVATE "-Wl,--version-script=${_version_script}"
            -static-libstdc++ -static-libgcc "-Wl,--exclude-libs,ALL")
        set_property(TARGET ${_target} APPEND PROPERTY LINK_DEPENDS "${_version_script}")
    endif()
    if(MINGW)
        target_link_options(${_target} PRIVATE "-static")
    endif()
    sfizz_enable_lto_if_needed(${_target})
endforeach()

# --- Installation

# The VST3 and AU plugins take the place of those of sfizz 1
if(NOT MSVC)
    if(APPLE)
        set(CLAP_PLUGIN_INSTALL_DIR "$ENV{HOME}/Library/Audio/Plug-Ins/CLAP" CACHE STRING
            "Install destination for the CLAP plugin")
        install(DIRECTORY "${SFIZZ2_CLAP_DIR}/sfizz.clap" DESTINATION "${CLAP_PLUGIN_INSTALL_DIR}"
            COMPONENT "clap" USE_SOURCE_PERMISSIONS)
    else()
        set(CLAP_PLUGIN_INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/lib/clap" CACHE STRING
            "Install destination for the CLAP plugin")
        install(PROGRAMS "${SFIZZ2_CLAP_DIR}/sfizz.clap" DESTINATION "${CLAP_PLUGIN_INSTALL_DIR}"
            COMPONENT "clap")
    endif()
    if(NOT PLUGIN_VST3)
        install(DIRECTORY "${SFIZZ2_CLAP_DIR}/sfizz.vst3" DESTINATION "${VST3_PLUGIN_INSTALL_DIR}"
            COMPONENT "vst" USE_SOURCE_PERMISSIONS)
    endif()
    if(APPLE AND NOT PLUGIN_AU)
        install(DIRECTORY "${SFIZZ2_CLAP_DIR}/sfizz.component" DESTINATION "${AU_PLUGIN_INSTALL_DIR}"
            COMPONENT "au" USE_SOURCE_PERMISSIONS)
    endif()
endif()
