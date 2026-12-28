sfizz_plugins_enable_warnings()

if(WIN32)
    set(PUREDATA_SUFFIX ".dll")
elseif(APPLE)
    set(PUREDATA_SUFFIX ".pd_darwin")
else()
    set(PUREDATA_SUFFIX ".pd_linux")
endif()

# --- Import library of pd.dll

if(WIN32)
    set(PD_IMP_DEF "${CMAKE_CURRENT_SOURCE_DIR}/external/pd/bin/pd.def")
    if(MSVC)
        set(PD_IMP_LIB "pd.lib")
        set(_command lib "/out:${PD_IMP_LIB}" "/def:${PD_IMP_DEF}" "/machine:${MSVC_C_ARCHITECTURE_ID}")
    else()
        find_program(PD_DLLTOOL_PROGRAM "dlltool" REQUIRED)
        set(PD_IMP_LIB "libpd.dll.a")
        set(_command "${PD_DLLTOOL_PROGRAM}" "-l" "${PD_IMP_LIB}" "-d" "${PD_IMP_DEF}")
    endif()
    add_custom_command(OUTPUT "${PD_IMP_LIB}" COMMAND ${_command} DEPENDS "${PD_IMP_DEF}")
    add_custom_target(pdex-implib-generated DEPENDS "${PD_IMP_LIB}")
    add_library(pdex-implib STATIC IMPORTED)
    set_target_properties(pdex-implib PROPERTIES
        IMPORTED_LOCATION "${CMAKE_CURRENT_BINARY_DIR}/${PD_IMP_LIB}")
    add_dependencies(pdex-implib pdex-implib-generated)
endif()

# --- External

set(PUREDATA_BINARY_DIR "${PROJECT_BINARY_DIR}/pd/sfizz")

set(PUREDATA_RESOURCES
    "sfizz~-help.pd"
    "example.sfz")

function(copy_puredata_resources TARGET SOURCE_DIR DESTINATION_DIR)
    set(_deps)
    foreach(res ${PUREDATA_RESOURCES})
        get_filename_component(_dir "${res}" DIRECTORY)
        file(MAKE_DIRECTORY "${DESTINATION_DIR}/${_dir}")
        add_custom_command(
            OUTPUT "${DESTINATION_DIR}/${res}"
            COMMAND "${CMAKE_COMMAND}" "-E" "copy"
                    "${SOURCE_DIR}/${res}" "${DESTINATION_DIR}/${res}"
            DEPENDS "${SOURCE_DIR}/${res}")
        list(APPEND _deps "${DESTINATION_DIR}/${res}")
    endforeach()
    add_custom_target("${TARGET}_puredata_resources" DEPENDS ${_deps})
    add_dependencies("${TARGET}" "${TARGET}_puredata_resources")
endfunction()

add_library(plugins_puredata MODULE sfizz_puredata.c)
target_link_libraries(plugins_puredata PRIVATE
    sfizz::import
    sfizz::sfizz
    plugins::pd
    plugins::version
)
set_target_properties(plugins_puredata PROPERTIES
    PREFIX ""
    SUFFIX "${PUREDATA_SUFFIX}"
    OUTPUT_NAME "sfizz"
    LIBRARY_OUTPUT_DIRECTORY "${PUREDATA_BINARY_DIR}/$<0:>")
if(APPLE)
    target_link_options(plugins_puredata PRIVATE -Wl,-undefined,suppress,-flat_namespace)
elseif(WIN32)
    target_link_libraries(plugins_puredata PRIVATE pdex-implib)
endif()
sfizz_plugins_set_link_options(plugins_puredata)

# Copy resources
copy_puredata_resources(plugins_puredata
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PUREDATA_BINARY_DIR}")

# --- Installation

sfizz_plugins_install(puredata "${PUREDATA_BINARY_DIR}" "${PD_PLUGIN_INSTALL_DIR}")
