set(SFIZZ2_CLAP_DIR "${PROJECT_BINARY_DIR}")

# --- Dependencies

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
    ClapPluginUi.cpp
    Factory.cpp
    Format.h
    Ids.h
    Parameters.cpp
    Parameters.h
    PresetDiscovery.cpp
    PresetDiscovery.h
    Session.cpp
    Session.h
    UiQueue.h
    Worker.h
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
        plugins::version
        sfizz2::desktop
        sfizz2::ui
)
target_compile_definitions(sfizz2_clap_core PRIVATE
    "SFIZZ2_EMAIL=\"${PROJECT_EMAIL}\""
)
# Only this target, since clap-wrapper adds its own and the VST3 SDK to this directory
sfizz_plugins_enable_warnings(sfizz2_clap_core)

# The CLAP is always there, because clap-wrapper gets the description of the AU from it
set(SFIZZ2_CLAP_FORMATS clap)
if(PLUGIN_VST3)
    list(APPEND SFIZZ2_CLAP_FORMATS vst3)
endif()
if(PLUGIN_AU)
    list(APPEND SFIZZ2_CLAP_FORMATS auv2)
endif()
string(TOUPPER "${SFIZZ2_CLAP_FORMATS}" _formats)

make_clapfirst_plugins(
    TARGET_NAME sfizz2
    IMPL_TARGET sfizz2_clap_core
    OUTPUT_NAME "sfizz"
    ENTRY_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Entry.cpp"
    BUNDLE_IDENTIFIER "tools.sfz.sfizz"
    BUNDLE_VERSION "${PROJECT_VERSION}"
    ASSET_OUTPUT_DIRECTORY "${SFIZZ2_CLAP_DIR}"
    PLUGIN_FORMATS ${_formats}
)

if(NOT PLUGIN_CLAP)
    set_target_properties(sfizz2_clap PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
target_compile_definitions(sfizz2_clap PRIVATE SFIZZ2_FORMAT=kClapFormat)
if(PLUGIN_VST3)
    target_compile_definitions(sfizz2_vst3 PRIVATE SFIZZ2_FORMAT=kVst3Format)
endif()
if(PLUGIN_AU)
    target_compile_definitions(sfizz2_auv2 PRIVATE SFIZZ2_FORMAT=kAuFormat)
endif()

# InitDll and ExitDll are in the static library of the VST3 SDK, from which the linker
# only takes what something refers to
if(WIN32 AND PLUGIN_VST3)
    target_sources(sfizz2_vst3 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/vst3.def")
endif()

# The same place whatever the generator and the configuration
if(APPLE)
    set(_vst3_dir "${SFIZZ2_CLAP_DIR}")
else()
    set(_vst3_dir "${SFIZZ2_CLAP_DIR}/sfizz.vst3/Contents/${VST3_PACKAGE_ARCHITECTURE}")
endif()
foreach(_format ${SFIZZ2_CLAP_FORMATS})
    set(_target sfizz2_${_format})
    set(_dir "${SFIZZ2_CLAP_DIR}")
    if(_format STREQUAL "vst3")
        set(_dir "${_vst3_dir}")
    endif()
    sfizz_plugins_enable_warnings(${_target})
    set_target_properties(${_target} PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_dir}")
    # No generator expression, because clap-wrapper runs commands in this directory
    foreach(_config Debug Release ${CMAKE_BUILD_TYPE} ${CMAKE_CONFIGURATION_TYPES})
        string(TOUPPER "${_config}" _config)
        set_property(TARGET ${_target} PROPERTY LIBRARY_OUTPUT_DIRECTORY_${_config} "${_dir}")
    endforeach()
    sfizz_plugins_set_link_options(${_target} "${CMAKE_CURRENT_SOURCE_DIR}/plugin.version")
endforeach()

# --- Installation

if(PLUGIN_CLAP AND APPLE)
    sfizz_plugins_install(clap "${SFIZZ2_CLAP_DIR}/sfizz.clap" "${CLAP_PLUGIN_INSTALL_DIR}")
elseif(PLUGIN_CLAP)
    sfizz_plugins_install(clap "${SFIZZ2_CLAP_DIR}/sfizz.clap" "${CLAP_PLUGIN_INSTALL_DIR}" PROGRAM)
endif()
if(PLUGIN_VST3)
    sfizz_plugins_install(vst "${SFIZZ2_CLAP_DIR}/sfizz.vst3" "${VST3_PLUGIN_INSTALL_DIR}")
endif()
if(PLUGIN_AU)
    sfizz_plugins_install(au "${SFIZZ2_CLAP_DIR}/sfizz.component" "${AU_PLUGIN_INSTALL_DIR}")
endif()
