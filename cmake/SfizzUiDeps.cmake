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

# Release archives hold the dependencies of all the plugins. Otherwise, only
# download those of the enabled ones.
if(SFIZZ_UI_BUILD_EDITOR OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
    # ---------------------------------------------------------------------------
    # VSTGUI (sfztools fork)
    # ---------------------------------------------------------------------------
    if(NOT SFIZZ_USE_SYSTEM_VST3SDK)
        CPMAddPackage(
            NAME vstgui
            GITHUB_REPOSITORY sfztools/vstgui
            GIT_TAG 6ab1209ac82fc7af0fd3904cd9095036cc1403f7
            DOWNLOAD_ONLY YES
        )
    endif()

    # ---------------------------------------------------------------------------
    # VST3 SDK (three separate steinbergmedia repositories)
    # ---------------------------------------------------------------------------
    if(NOT SFIZZ_USE_SYSTEM_VST3SDK)
        CPMAddPackage(
            NAME vst3_base
            GITHUB_REPOSITORY steinbergmedia/vst3_base
            GIT_TAG v3.7.10_build_14
            DOWNLOAD_ONLY YES
        )
        CPMAddPackage(
            NAME vst3_pluginterfaces
            GITHUB_REPOSITORY steinbergmedia/vst3_pluginterfaces
            GIT_TAG v3.7.10_build_14
            DOWNLOAD_ONLY YES
        )
        CPMAddPackage(
            NAME vst3_public_sdk
            GITHUB_REPOSITORY steinbergmedia/vst3_public_sdk
            GIT_TAG v3.7.10_build_14
            DOWNLOAD_ONLY YES
        )

        # The VST3 SDK sources use includes like "pluginterfaces/base/funknown.h"
        # which assume all three repos sit as siblings under one root directory.
        # The individual repos' CMakeLists.txt depend on the full SDK build system
        # (smtg_target_setup_universal_binary etc.), so we can't use their targets
        # directly. Instead we recreate the expected directory layout with symlinks
        # and compile the sources manually in plugins/vst/cmake/VST3SDK.cmake.
        set(VST3SDK_BASEDIR "${CMAKE_BINARY_DIR}/vst3sdk" CACHE PATH "VST3 SDK merged source directory")
        file(MAKE_DIRECTORY "${VST3SDK_BASEDIR}")
        if(NOT EXISTS "${VST3SDK_BASEDIR}/base")
            file(CREATE_LINK "${vst3_base_SOURCE_DIR}" "${VST3SDK_BASEDIR}/base" SYMBOLIC)
        endif()
        if(NOT EXISTS "${VST3SDK_BASEDIR}/pluginterfaces")
            file(CREATE_LINK "${vst3_pluginterfaces_SOURCE_DIR}" "${VST3SDK_BASEDIR}/pluginterfaces" SYMBOLIC)
        endif()
        if(NOT EXISTS "${VST3SDK_BASEDIR}/public.sdk")
            file(CREATE_LINK "${vst3_public_sdk_SOURCE_DIR}" "${VST3SDK_BASEDIR}/public.sdk" SYMBOLIC)
        endif()
    endif()

    # ---------------------------------------------------------------------------
    # AU wrapper (sfztools)
    # ---------------------------------------------------------------------------
    CPMAddPackage(
        NAME sfzt_auwrapper
        GITHUB_REPOSITORY sfztools/sfzt_auwrapper
        GIT_TAG 4ad0429a38b8aad3d823ca398ec7e72874a2f236
        DOWNLOAD_ONLY YES
    )

    # ---------------------------------------------------------------------------
    # stb_image (single-header image loader)
    # ---------------------------------------------------------------------------
    CPMAddPackage(
        NAME stb
        GITHUB_REPOSITORY nothings/stb
        GIT_TAG 21866938dc8288aec83f31bb02e655a0d3847cd7
        DOWNLOAD_ONLY YES
    )
endif()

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
if(PLUGIN_SFIZZ2_CLAP OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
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
    # in sfizz 1, default values which follow the instrument, and a build fix for
    # 32-bit Windows
    find_package(Git REQUIRED)
    CPMAddPackage(
        NAME clap-wrapper
        GITHUB_REPOSITORY free-audio/clap-wrapper
        GIT_TAG c3a2531a5e66572b4246fc64271e2103d0de37bb # v0.18.0
        DOWNLOAD_ONLY YES
        UPDATE_DISCONNECTED YES # or it patches again each time
        # Start from the original files when the patches change
        PATCH_COMMAND "${GIT_EXECUTABLE}" checkout -- .
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace
            "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-automation.patch"
            "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-defaults.patch"
            "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-au-vst3-sdk-state.patch"
            "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-win32-calling-convention.patch"
    )
    # The version which clap-wrapper is meant for, unlike the one of sfizz 1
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
# Visage, which draws the UI of sfizz 2
# ---------------------------------------------------------------------------
if(PLUGIN_SFIZZ2_CLAP OR PLUGIN_SFIZZ2_LV2 OR SFIZZ_UI_DOWNLOAD_DEPENDENCIES_ONLY)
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

# stb_image
if(SFIZZ_UI_BUILD_EDITOR)
    add_library(sfizz_ui_stb_image INTERFACE)
    add_library(plugins::stb_image ALIAS sfizz_ui_stb_image)
    target_include_directories(sfizz_ui_stb_image SYSTEM INTERFACE "${stb_SOURCE_DIR}")
endif()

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
