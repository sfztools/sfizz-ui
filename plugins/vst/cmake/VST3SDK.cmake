find_package(Threads REQUIRED)

# VST3 SDK source directories (populated by CPM in SfizzUiDeps.cmake)
# The VST3 SDK source files use includes like "pluginterfaces/base/funknown.h"
# which expect a merged directory structure. We recreate this by creating
# symlinks (or directory copies on Windows) in the build tree.
if(SFIZZ_USE_SYSTEM_VST3SDK)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(VST3SDK "vst3sdk" REQUIRED)
    set(VST3SDK_BASEDIR "${VST3SDK_INCLUDE_DIRS}")
else()
    set(VST3SDK_BASEDIR "${CMAKE_CURRENT_BINARY_DIR}/vst3sdk-merged")
    file(MAKE_DIRECTORY "${VST3SDK_BASEDIR}")
    file(CREATE_LINK "${vst3_base_SOURCE_DIR}" "${VST3SDK_BASEDIR}/base" SYMBOLIC)
    file(CREATE_LINK "${vst3_pluginterfaces_SOURCE_DIR}" "${VST3SDK_BASEDIR}/pluginterfaces" SYMBOLIC)
    file(CREATE_LINK "${vst3_public_sdk_SOURCE_DIR}" "${VST3SDK_BASEDIR}/public.sdk" SYMBOLIC)
endif()

# Derived directory variables for source file references
set(VST3SDK_BASE_DIR "${VST3SDK_BASEDIR}/base")
set(VST3SDK_PLUGINTERFACES_DIR "${VST3SDK_BASEDIR}/pluginterfaces")
set(VST3SDK_PUBLIC_SDK_DIR "${VST3SDK_BASEDIR}/public.sdk")

# Common include directory for all VST3 SDK consumers
set(VST3SDK_INCLUDE_DIRS "${VST3SDK_BASEDIR}")

# --- VST3SDK ---
add_library(vst3sdk STATIC EXCLUDE_FROM_ALL
    "${VST3SDK_BASE_DIR}/source/baseiids.cpp"
    "${VST3SDK_BASE_DIR}/source/fbuffer.cpp"
    "${VST3SDK_BASE_DIR}/source/fdebug.cpp"
    "${VST3SDK_BASE_DIR}/source/fdynlib.cpp"
    "${VST3SDK_BASE_DIR}/source/fobject.cpp"
    "${VST3SDK_BASE_DIR}/source/fstreamer.cpp"
    "${VST3SDK_BASE_DIR}/source/fstring.cpp"
    "${VST3SDK_BASE_DIR}/source/timer.cpp"
    "${VST3SDK_BASE_DIR}/source/updatehandler.cpp"
    "${VST3SDK_BASE_DIR}/thread/source/fcondition.cpp"
    "${VST3SDK_BASE_DIR}/thread/source/flock.cpp"
    "${VST3SDK_PLUGINTERFACES_DIR}/base/conststringtable.cpp"
    "${VST3SDK_PLUGINTERFACES_DIR}/base/coreiids.cpp"
    "${VST3SDK_PLUGINTERFACES_DIR}/base/funknown.cpp"
    "${VST3SDK_PLUGINTERFACES_DIR}/base/ustring.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/common/commoniids.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/common/memorystream.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/common/pluginview.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/main/pluginfactory.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstaudioeffect.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstbus.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstcomponent.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstcomponentbase.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vsteditcontroller.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstinitiids.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstnoteexpressiontypes.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstparameters.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstpresetfile.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstrepresentation.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/utility/stringconvert.cpp")
if(WIN32)
    target_sources(vst3sdk PRIVATE
        "${VST3SDK_PUBLIC_SDK_DIR}/source/common/threadchecker_win32.cpp")
elseif(APPLE)
    target_sources(vst3sdk PRIVATE
        "${VST3SDK_PUBLIC_SDK_DIR}/source/common/threadchecker_mac.mm")
else()
    target_sources(vst3sdk PRIVATE
        "${VST3SDK_PUBLIC_SDK_DIR}/source/common/threadchecker_linux.cpp")
endif()
target_include_directories(vst3sdk PUBLIC ${VST3SDK_INCLUDE_DIRS})
target_link_libraries(vst3sdk PUBLIC Threads::Threads)
if(APPLE)
    target_link_libraries(vst3sdk PUBLIC ${APPLE_FOUNDATION_LIBRARY})
endif()
if(MINGW)
    target_compile_definitions(vst3sdk PUBLIC
        "_NATIVE_WCHAR_T_DEFINED=1" "__wchar_t=wchar_t")
endif()
set(_vst_release_build_types MinSizeRel Release RelWithDebInfo)
if(CMAKE_BUILD_TYPE IN_LIST _vst_release_build_types)
    target_compile_definitions(vst3sdk PUBLIC "RELEASE")
else()
    target_compile_definitions(vst3sdk PUBLIC "DEVELOPMENT")
endif()

function(plugin_add_vst3sdk NAME)
    target_link_libraries("${NAME}" PRIVATE vst3sdk)
    target_sources("${NAME}" PRIVATE
        "${VST3SDK_PUBLIC_SDK_DIR}/source/main/moduleinit.cpp"
        "${VST3SDK_PUBLIC_SDK_DIR}/source/main/pluginfactory.cpp")
    if(WIN32)
        target_sources("${NAME}" PRIVATE
            "${VST3SDK_PUBLIC_SDK_DIR}/source/main/dllmain.cpp")
    elseif(APPLE)
        target_sources("${NAME}" PRIVATE
            "${VST3SDK_PUBLIC_SDK_DIR}/source/main/macmain.cpp")
    else()
        target_sources("${NAME}" PRIVATE
            "${VST3SDK_PUBLIC_SDK_DIR}/source/main/linuxmain.cpp")
    endif()
endfunction()

# --- VST3SDK hosting ---
add_library(vst3sdk_hosting STATIC EXCLUDE_FROM_ALL
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/connectionproxy.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/eventlist.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/hostclasses.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/parameterchanges.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/pluginterfacesupport.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/plugprovider.cpp"
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/hosting/processdata.cpp")
target_link_libraries(vst3sdk_hosting PUBLIC vst3sdk)

# --- VSTGUI ---
add_library(vst3sdk_vstgui STATIC EXCLUDE_FROM_ALL
    "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstguieditor.cpp")
if(WIN32)
    target_sources(vst3sdk_vstgui PRIVATE
        "${VST3SDK_PUBLIC_SDK_DIR}/source/vst/vstgui_win32_bundle_support.cpp")
    target_compile_definitions(vst3sdk_vstgui PRIVATE "SMTG_MODULE_IS_BUNDLE=1")
endif()
target_link_libraries(vst3sdk_vstgui PUBLIC vst3sdk plugins::vstgui)

function(plugin_add_vstgui NAME)
    target_link_libraries("${NAME}" PRIVATE vst3sdk_vstgui)
endfunction()

# --- Warning suppressions ---
foreach(_target vst3sdk_vstgui vst3sdk)
    gw_target_warn("${_target}" PUBLIC
        "-Wno-extra"
        "-Wno-class-memaccess")
    gw_target_warn("${_target}" PRIVATE
        "-Wno-multichar"
        "-Wno-reorder"
        "-Wno-class-memaccess"
        "-Wno-ignored-qualifiers"
        "-Wno-unknown-pragmas"
        "-Wno-unused-function"
        "-Wno-unused-parameter"
        "-Wno-unused-variable")
endforeach()
