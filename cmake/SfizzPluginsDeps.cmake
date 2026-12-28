# The dependencies, which CPM downloads into CPM_SOURCE_CACHE if it is set

# The archive of the source code has them already, see scripts/package-source.sh. It
# comes before the environment variable CPM_SOURCE_CACHE, but not before the option.
set(_bundle "${PROJECT_SOURCE_DIR}/external")
if(NOT CPM_SOURCE_CACHE AND EXISTS "${_bundle}/cpm-cache")
    message(STATUS "Using the dependencies in ${_bundle}")
    set(CPM_SOURCE_CACHE "${_bundle}/cpm-cache" CACHE PATH "Directory to download CPM dependencies" FORCE)
    # Those that Visage downloads itself
    file(GLOB _names RELATIVE "${_bundle}/fetchcontent" "${_bundle}/fetchcontent/*")
    foreach(_name ${_names})
        string(TOUPPER "${_name}" _upper)
        set(FETCHCONTENT_SOURCE_DIR_${_upper} "${_bundle}/fetchcontent/${_name}" CACHE PATH "")
    endforeach()
endif()

include(CPM)

# There is no Git repository in these, so CPM would warn that it can't check them
if(CPM_SOURCE_CACHE STREQUAL "${_bundle}/cpm-cache")
    function(cpm_check_git_working_dir_is_clean REPO_PATH GIT_TAG IS_CLEAN)
        set(${IS_CLEAN} TRUE PARENT_SCOPE)
    endfunction()
endif()

if(SFIZZ_USE_SYSTEM_DEPS)
    set(CPM_USE_LOCAL_PACKAGES ON)
endif()

# ---------------------------------------------------------------------------
# Abseil, only for GCC 9, which the toolchain of MOD devices has. The version
# that sfizz would download needs GCC 10.
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 10)
    CPMAddPackage(
        NAME absl
        GITHUB_REPOSITORY abseil/abseil-cpp
        GIT_TAG 20260107.1
        EXCLUDE_FROM_ALL YES
        SYSTEM YES
        OPTIONS
            "BUILD_SHARED_LIBS OFF"
            "ABSL_PROPAGATE_CXX_STD ON"
            "ABSL_ENABLE_INSTALL OFF"
            "CMAKE_CXX_STANDARD 17"
    )
endif()

# ---------------------------------------------------------------------------
# sfizz library (core DSP engine)
#
# Always pin commits, not branches: the CI dependency cache is keyed on this
# file, so a branch would silently stay at whatever commit was cached first.
# To update, replace the hash with a newer commit of the main branch.
# ---------------------------------------------------------------------------
set(_enable_lto "${ENABLE_LTO}")
CPMAddPackage(
    NAME sfizz
    GITHUB_REPOSITORY sfztools/sfizz
    GIT_TAG ecef627bc96b5d283451d65de6a2a8c66fd9593b # sfztools/sfizz#1480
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
        "CMAKE_CXX_STANDARD 17" # as the LV2 plugin
)
# In the builds other than Release, sfizz turns this one off in the cache
set(ENABLE_LTO "${_enable_lto}" CACHE BOOL "Enable Link Time Optimization in the Release builds" FORCE)

# Download the sources of a package, and apply patches to them. It is a macro so
# that the caller gets <NAME>_SOURCE_DIR.
macro(sfizz_plugins_add_patched_package NAME REPOSITORY VERSION)
    if(NOT CPM_SOURCE_CACHE STREQUAL "${_bundle}/cpm-cache") # where they are already applied
        find_package(Git REQUIRED)
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ARGN})
    # The folder in the cache depends on the version and on the contents of the
    # patches, so that the branches and the copies of this repository can share it
    set(_key "${VERSION}")
    foreach(_patch ${ARGN})
        file(SHA256 "${_patch}" _hash)
        string(SHA256 _key "${_key}${_hash}")
    endforeach()
    string(SUBSTRING "${_key}" 0 12 _key) # paths are short on Windows
    CPMAddPackage(
        NAME ${NAME}
        GITHUB_REPOSITORY ${REPOSITORY}
        GIT_TAG ${VERSION}
        CUSTOM_CACHE_KEY ${_key}
        DOWNLOAD_ONLY YES
        UPDATE_DISCONNECTED YES # or it patches again each time
        # Without a cache, patch the original files again when the patches change
        PATCH_COMMAND "${GIT_EXECUTABLE}" checkout -- .
        COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace ${ARGN}
        COMMAND "${CMAKE_COMMAND}" -E echo "Patches ${_key}"
    )
endmacro()

# SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY downloads the dependencies of all the
# plugins. Otherwise, only download those of the enabled ones. It is not for the sfizz
# library, which would download what its own tools need too, such as another miniaudio.

# ---------------------------------------------------------------------------
# LV2 headers (plugin specification)
# ---------------------------------------------------------------------------
if((PLUGIN_LV2 AND NOT SFIZZ_USE_SYSTEM_LV2) OR SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
    CPMAddPackage(
        NAME lv2
        GITHUB_REPOSITORY lv2/lv2
        GIT_TAG v1.18.10
        DOWNLOAD_ONLY YES
    )
endif()

# ---------------------------------------------------------------------------
# CLAP, and clap-wrapper which makes the VST3 and AU plugins from it.
# They are configured in plugins/clap.
# ---------------------------------------------------------------------------
if(SFIZZ_PLUGINS_BUILD_CLAP OR SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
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
    # and names of the key switches in VST3
    set(_wrapper_patches
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-automation.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-defaults.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-vst3-keyswitches.patch"
        "${PROJECT_SOURCE_DIR}/cmake/patches/clap-wrapper-au-vst3-sdk-state.patch")
    sfizz_plugins_add_patched_package(clap-wrapper free-audio/clap-wrapper
        c3a2531a5e66572b4246fc64271e2103d0de37bb # v0.18.0
        ${_wrapper_patches})
    # The version which clap-wrapper is meant for
    CPMAddPackage(
        NAME vst3sdk
        GITHUB_REPOSITORY steinbergmedia/vst3sdk
        GIT_TAG v3.8.0_build_66
        GIT_SUBMODULES base cmake pluginterfaces public.sdk
        DOWNLOAD_ONLY YES
    )
    if(APPLE OR SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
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
if(SFIZZ_PLUGINS_BUILD_EDITOR OR SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
    # Declared before Visage, which would fetch it from gitlab.freedesktop.org
    include(FetchContent)
    FetchContent_Declare(freetype
        GIT_REPOSITORY https://github.com/freetype/freetype.git
        GIT_TAG 3bd82b5f543bc84ccf2b1d0cdb63b95218099ee6 # VER-2-14-1
        EXCLUDE_FROM_ALL
    )
    # Patch: the window of the standalone application could stop on Linux, until the
    # mouse moved
    sfizz_plugins_add_patched_package(visage-source VitalAudio/visage
        c4b9f297693f1241c12312f4d3121c1c4b4017c5 # main, 2026-12-02
        "${PROJECT_SOURCE_DIR}/cmake/patches/visage-x11-event-loop.patch")
    CPMAddPackage(
        NAME visage
        SOURCE_DIR "${visage-source_SOURCE_DIR}"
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
# used in plugins/standalone.
# ---------------------------------------------------------------------------
if(SFIZZ_PLUGINS_STANDALONE OR SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
    CPMAddPackage(
        NAME miniaudio
        GITHUB_REPOSITORY mackron/miniaudio
        GIT_TAG 877ea4a7c2601c7b0f2a44e83dfac42e6470fea6 # 0.11.26
        DOWNLOAD_ONLY YES
    )
    # Patch: a build fix for recent versions of Visual Studio
    sfizz_plugins_add_patched_package(libremidi celtera/libremidi
        390707b5d18b590509e823386f03fa712ef6ac1b # v5.4.3
        "${PROJECT_SOURCE_DIR}/cmake/patches/libremidi-msvc-noexcept.patch")
endif()

# ---------------------------------------------------------------------------
# PureData headers (m_pd.h)
# ---------------------------------------------------------------------------
if(PLUGIN_PUREDATA OR SFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY)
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
if(PLUGIN_LV2)
    add_library(sfizz_plugins_lv2 INTERFACE)
    add_library(plugins::lv2 ALIAS sfizz_plugins_lv2)
    if(SFIZZ_USE_SYSTEM_LV2)
        find_path(LV2_INCLUDE_DIR "lv2.h" PATH_SUFFIXES "lv2")
        if(NOT LV2_INCLUDE_DIR)
            message(FATAL_ERROR "Cannot find lv2 include directory")
        endif()
        message(STATUS "Found system lv2: ${LV2_INCLUDE_DIR}")
        target_include_directories(sfizz_plugins_lv2 SYSTEM INTERFACE "${LV2_INCLUDE_DIR}")
    else()
        target_include_directories(sfizz_plugins_lv2 SYSTEM INTERFACE "${lv2_SOURCE_DIR}/include")
    endif()
endif()

# PureData headers
if(PLUGIN_PUREDATA)
    add_library(sfizz_plugins_pd INTERFACE)
    add_library(plugins::pd ALIAS sfizz_plugins_pd)
    find_path(PD_INCLUDE_BASEDIR "m_pd.h" PATH_SUFFIXES "pd")
    if(PD_INCLUDE_BASEDIR)
        message(STATUS "Puredata headers: ${PD_INCLUDE_BASEDIR}")
        target_include_directories(sfizz_plugins_pd SYSTEM INTERFACE "${PD_INCLUDE_BASEDIR}")
    else()
        message(STATUS "Puredata headers not found, using CPM source")
        target_include_directories(sfizz_plugins_pd SYSTEM INTERFACE "${pure-data_SOURCE_DIR}/src")
    endif()
endif()
