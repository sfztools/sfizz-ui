include(CheckCXXCompilerFlag)
include(CheckCXXSourceCompiles)

# Automatically pick up bundled offline CPM cache in release tarballs if present
if(NOT CPM_SOURCE_CACHE AND NOT DEFINED ENV{CPM_SOURCE_CACHE})
    if(EXISTS "${PROJECT_SOURCE_DIR}/external/cpm-cache")
        set(CPM_SOURCE_CACHE "${PROJECT_SOURCE_DIR}/external/cpm-cache" CACHE PATH "Bundled CPM source cache")
        message(STATUS "Using bundled CPM source cache: ${CPM_SOURCE_CACHE}")
    endif()
endif()

include(CPM)

if(SFIZZ_USE_SYSTEM_DEPS)
    set(CPM_USE_LOCAL_PACKAGES ON)
endif()

# Propagate download-only mode to sfizz library's own CPM dependencies
if(SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
    set(SFIZZ_DOWNLOAD_DEPENDENCIES_ONLY ON CACHE BOOL "" FORCE)
endif()

# ---------------------------------------------------------------------------
# sfizz library (core DSP engine)
#
# Always pin commits, not branches: the CI dependency cache is keyed on this
# file, so a branch would silently stay at whatever commit was cached first.
# To update, replace the hash with a newer commit of the develop branch.
# ---------------------------------------------------------------------------
CPMAddPackage(
    NAME sfizz
    GITHUB_REPOSITORY sfztools/sfizz
    GIT_TAG 8f58bd979305f454989c9c783c6ec0a21fe8dc41 # develop, 2026-12-20
    EXCLUDE_FROM_ALL YES
    SYSTEM YES
    OPTIONS
        "SFIZZ_JACK OFF"
        "SFIZZ_RENDER OFF"
        "SFIZZ_TESTS OFF"
        "SFIZZ_DEMOS OFF"
        "SFIZZ_DEVTOOLS OFF"
        "SFIZZ_BENCHMARKS OFF"
        "SFIZZ_SHARED OFF"
        "SFIZZ_STATIC ON"
        "SFIZZ_INSTALL OFF"
)

# SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY downloads the dependencies of all the
# plugins. Otherwise, only download those of the enabled ones.

# ---------------------------------------------------------------------------
# LV2 headers (plugin specification)
# ---------------------------------------------------------------------------
if(NOT SFIZZ_USE_SYSTEM_LV2)
    CPMAddPackage(
        NAME lv2
        GITHUB_REPOSITORY lv2/lv2
        GIT_TAG v1.18.10
        DOWNLOAD_ONLY YES
    )
endif()

# ---------------------------------------------------------------------------
# CLAP, and clap-wrapper which makes the VST3 and AU plugins from it.
# They are configured in plugins/sfizz2/clap.
# ---------------------------------------------------------------------------
if(SFIZZ_UI_BUILD_CLAP OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
    CPMAddPackage(
        NAME clap
        GITHUB_REPOSITORY free-audio/clap
        GIT_TAG 195b42a004144fab0b3cf95e9c067187d15365b7 # 1.2.10
        DOWNLOAD_ONLY YES
    )
    CPMAddPackage(
        NAME clap-helpers
        GITHUB_REPOSITORY free-audio/clap-helpers
        GIT_TAG a380c978f429103e08afc1d17e9efbf3e3c96ee2 # main, 2026-11
        DOWNLOAD_ONLY YES
    )
    # Patches: every point of the automation and the sessions of the AU plugin as
    # in sfizz 1, default values and hidden parameters which follow the instrument,
    # names of the key switches in VST3, and a build fix for 32-bit Windows
    find_package(Git REQUIRED)
    set(_wrapper_patches
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-automation.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-defaults.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-keyswitches.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-au-vst3-sdk-state.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-win32-calling-convention.patch")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_wrapper_patches})
    # In the command, so that the sources are patched again when a patch changes
    set(_wrapper_patches_hash "")
    foreach(_patch IN LISTS _wrapper_patches)
        file(SHA256 "${_patch}" _hash)
        string(SHA256 _wrapper_patches_hash "${_wrapper_patches_hash}${_hash}")
    endforeach()
    CPMAddPackage(
        NAME clap-wrapper
        GITHUB_REPOSITORY free-audio/clap-wrapper
        GIT_TAG c3a2531a5e66572b4246fc64271e2103d0de37bb # v0.18.0
        DOWNLOAD_ONLY YES
        UPDATE_DISCONNECTED YES # or it patches again each time
        # Start from the original files when the patches change
        PATCH_COMMAND "${GIT_EXECUTABLE}" checkout -- .
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace ${_wrapper_patches}
        COMMAND "${CMAKE_COMMAND}" -E echo "Patches ${_wrapper_patches_hash}"
    )
    # The version which clap-wrapper is meant for
    CPMAddPackage(
        NAME vst3sdk
        GITHUB_REPOSITORY steinbergmedia/vst3sdk
        GIT_TAG v3.8.0_build_66
        GIT_SUBMODULES base cmake pluginterfaces public.sdk
        DOWNLOAD_ONLY YES
    )
    if(APPLE OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
        CPMAddPackage(
            NAME AudioUnitSDK
            GITHUB_REPOSITORY apple/AudioUnitSDK
            GIT_TAG AudioUnitSDK-1.1.0
            DOWNLOAD_ONLY YES
        )
    endif()
endif()

# ---------------------------------------------------------------------------
# Visage, which draws the UI
# ---------------------------------------------------------------------------
if(SFIZZ_UI_BUILD_CLAP OR (PLUGIN_LV2 AND PLUGIN_LV2_UI) OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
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
endif()

# ---------------------------------------------------------------------------
# Audio and MIDI devices of the standalone application. Both are only headers,
# used in plugins/sfizz2/standalone.
# ---------------------------------------------------------------------------
if(SFIZZ_UI_STANDALONE OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
    CPMAddPackage(
        NAME miniaudio
        GITHUB_REPOSITORY mackron/miniaudio
        GIT_TAG 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6 # 0.11.26
        DOWNLOAD_ONLY YES
    )
    CPMAddPackage(
        NAME libremidi
        GITHUB_REPOSITORY celtera/libremidi
        GIT_TAG 390707b5d18b590509e823386f03fa712ef6ac1b # v5.4.3
        DOWNLOAD_ONLY YES
        UPDATE_DISCONNECTED YES
        # A build fix for recent versions of Visual Studio
        PATCH_COMMAND "${GIT_EXECUTABLE}" checkout -- .
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace
            "${PROJECT_SOURCE_DIR}/cmake/patches/libremidi-msvc-noexcept.patch"
    )
endif()

# ---------------------------------------------------------------------------
# PureData headers (m_pd.h)
# ---------------------------------------------------------------------------
if(PLUGIN_PUREDATA OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
    CPMAddPackage(
        NAME pure-data
        GITHUB_REPOSITORY pure-data/pure-data
        GIT_TAG 0.57-1
        DOWNLOAD_ONLY YES
    )
endif()

# ---------------------------------------------------------------------------
# Interface targets for header-only dependencies
# ---------------------------------------------------------------------------

# LV2 headers
add_library(sfizz_ui_lv2 INTERFACE)
add_library(plugins::lv2 ALIAS sfizz_ui_lv2)
if(SFIZZ_USE_SYSTEM_LV2)
    find_path(LV2_INCLUDE_DIR "lv2.h" PATH_SUFFIXES "lv2")
    if(NOT LV2_INCLUDE_DIR)
        message(FATAL_ERROR "Cannot find lv2 include directory")
    endif()
    message(STATUS "Found system lv2: ${LV2_INCLUDE_DIR}")
    target_include_directories(sfizz_ui_lv2 SYSTEM INTERFACE "${LV2_INCLUDE_DIR}")
else()
    target_include_directories(sfizz_ui_lv2 SYSTEM INTERFACE "${lv2_SOURCE_DIR}/include")
endif()

# PureData headers
if(PLUGIN_PUREDATA)
    add_library(sfizz_ui_pd INTERFACE)
    add_library(plugins::pd ALIAS sfizz_ui_pd)
    find_path(PD_INCLUDE_BASEDIR "m_pd.h" PATH_SUFFIXES "pd")
    if(PD_INCLUDE_BASEDIR)
        message(STATUS "Puredata headers: ${PD_INCLUDE_BASEDIR}")
        target_include_directories(sfizz_ui_pd SYSTEM INTERFACE "${PD_INCLUDE_BASEDIR}")
    else()
        message(STATUS "Puredata headers not found, using CPM source")
        target_include_directories(sfizz_ui_pd SYSTEM INTERFACE "${pure-data_SOURCE_DIR}/src")
    endif()
endif()
