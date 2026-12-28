# Folders of the plugins, and the installation. The Windows builds of Visual
# Studio are installed by scripts/innosetup.iss.in instead.

include(GNUInstallDirs)

if(APPLE)
    set(_audio "$ENV{HOME}/Library/Audio/Plug-Ins")
    set(AU_PLUGIN_INSTALL_DIR "${_audio}/Components" CACHE STRING "Install destination of the AU plugin")
    set(STANDALONE_INSTALL_DIR "$ENV{HOME}/Applications" CACHE STRING "Install destination of the standalone application")
    set(_clap "${_audio}/CLAP")
    set(_lv2 "${_audio}/LV2")
    set(_pd "$ENV{HOME}/Library/Pd")
    set(_vst3 "${_audio}/VST3")
else()
    # The specifications of CLAP and VST3 only have `lib`, even where the
    # libraries are in `lib64`
    set(_clap "${CMAKE_INSTALL_PREFIX}/lib/clap")
    set(_lv2 "${CMAKE_INSTALL_FULL_LIBDIR}/lv2")
    set(_pd "${CMAKE_INSTALL_PREFIX}/lib/pd/extra")
    set(_vst3 "${CMAKE_INSTALL_PREFIX}/lib/vst3")
endif()
set(CLAP_PLUGIN_INSTALL_DIR "${_clap}" CACHE STRING "Install destination of the CLAP plugin")
set(LV2_PLUGIN_INSTALL_DIR "${_lv2}" CACHE STRING "Install destination of the LV2 bundle")
set(PD_PLUGIN_INSTALL_DIR "${_pd}" CACHE STRING "Install destination of the Pure Data external")
set(VST3_PLUGIN_INSTALL_DIR "${_vst3}" CACHE STRING "Install destination of the VST3 bundle")

# Install a file or a folder of the build, which `uninstall` removes
#   COMPONENT    Name of the component of the installation
#   PATH         What to install
#   DESTINATION  The folder where it goes
# At the end, PROGRAM or FILE unless it is a folder
function(sfizz_plugins_install COMPONENT PATH DESTINATION)
    if(MSVC)
        return()
    endif()
    if("${ARGN}" STREQUAL "PROGRAM")
        install(PROGRAMS "${PATH}" DESTINATION "${DESTINATION}" COMPONENT "${COMPONENT}")
    elseif("${ARGN}" STREQUAL "FILE")
        install(FILES "${PATH}" DESTINATION "${DESTINATION}" COMPONENT "${COMPONENT}")
    else()
        install(DIRECTORY "${PATH}" DESTINATION "${DESTINATION}" COMPONENT "${COMPONENT}" USE_SOURCE_PERMISSIONS)
    endif()
    get_filename_component(_name "${PATH}" NAME)
    get_filename_component(_installed "${DESTINATION}/${_name}" ABSOLUTE BASE_DIR "${CMAKE_INSTALL_PREFIX}")
    set_property(GLOBAL APPEND PROPERTY SFIZZ_PLUGINS_INSTALLED "${_installed}")
endfunction()

function(sfizz_plugins_add_uninstall_target)
    get_property(_installed GLOBAL PROPERTY SFIZZ_PLUGINS_INSTALLED)
    if(NOT _installed OR TARGET uninstall)
        return()
    endif()
    file(CONFIGURE OUTPUT "${PROJECT_BINARY_DIR}/uninstall.cmake" @ONLY CONTENT [[
set(_installed "@_installed@")
foreach(_path IN LISTS _installed)
    set(_path "$ENV{DESTDIR}${_path}")
    if(EXISTS "${_path}")
        message(STATUS "Removing ${_path}")
        file(REMOVE_RECURSE "${_path}")
    endif()
endforeach()
]])
    add_custom_target(uninstall COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_BINARY_DIR}/uninstall.cmake")
endfunction()
