set(SESSIONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/sessions")

# --- VST3 --- #

# Add a test named <name>, for the bundle <plugin> made by the target
# <plugin_target>, whose expected results are in sessions/<results>
function(add_vst3_sessions_test name sdk_dir sdk_target plugin_target plugin results)
    set(_target "${name}_test")
    set(_hosting_dir "${sdk_dir}/public.sdk/source/vst/hosting")
    add_executable(${_target} vst3_sessions_test.cpp "${_hosting_dir}/module.cpp")
    if(WIN32)
        target_sources(${_target} PRIVATE "${_hosting_dir}/module_win32.cpp")
        target_link_libraries(${_target} PRIVATE ole32 shell32)
    elseif(APPLE)
        set(_module_source "${_hosting_dir}/module_mac.mm")
        target_sources(${_target} PRIVATE "${_module_source}")
        set_source_files_properties("${_module_source}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_link_libraries(${_target} PRIVATE "${APPLE_COCOA_LIBRARY}")
    else()
        target_sources(${_target} PRIVATE "${_hosting_dir}/module_linux.cpp")
        target_link_libraries(${_target} PRIVATE ${CMAKE_DL_LIBS})
    endif()
    target_link_libraries(${_target} PRIVATE ${sdk_target})
    add_dependencies(${_target} ${plugin_target})
    add_test(NAME ${name}
        COMMAND ${_target} "${plugin}" "${SESSIONS_DIR}" "${SESSIONS_DIR}/${results}")
endfunction()

if(PLUGIN_VST3)
    get_target_property(_vst3sdk_dir vst3sdk INTERFACE_INCLUDE_DIRECTORIES)
    add_vst3_sessions_test(vst3_sessions "${_vst3sdk_dir}" vst3sdk_hosting
        plugins_vst3 "${PROJECT_BINARY_DIR}/${PROJECT_NAME}.vst3" vst3)
endif()
if(PLUGIN_SFIZZ2_CLAP)
    set(_hosting_dir "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting")
    add_library(sfizz2_vst3_hosting STATIC EXCLUDE_FROM_ALL
        "${_hosting_dir}/hostclasses.cpp"
        "${_hosting_dir}/pluginterfacesupport.cpp")
    target_link_libraries(sfizz2_vst3_hosting PUBLIC base-sdk-vst3)
    add_vst3_sessions_test(sfizz2_vst3_sessions "${vst3sdk_SOURCE_DIR}" sfizz2_vst3_hosting
        sfizz2_vst3 "${PROJECT_BINARY_DIR}/sfizz-2/sfizz.vst3" vst3-sfizz2)
endif()

# --- LV2 --- #
if((PLUGIN_LV2 OR PLUGIN_SFIZZ2_LV2) AND NOT WIN32 AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LILV REQUIRED IMPORTED_TARGET lilv-0)
    add_executable(lv2_sessions_test lv2_sessions_test.cpp)
    target_link_libraries(lv2_sessions_test PRIVATE PkgConfig::LILV)
    if(PLUGIN_LV2)
        add_dependencies(lv2_sessions_test plugins_lv2)
        add_test(NAME lv2_sessions
            COMMAND lv2_sessions_test "${PROJECT_BINARY_DIR}/${PROJECT_NAME}.lv2" "${SESSIONS_DIR}")
    endif()
    if(PLUGIN_SFIZZ2_LV2 AND NOT SFIZZ2_LV2_MOD)
        add_dependencies(lv2_sessions_test sfizz2_lv2)
        add_test(NAME sfizz2_lv2_sessions
            COMMAND lv2_sessions_test "${PROJECT_BINARY_DIR}/sfizz-2/sfizz.lv2" "${SESSIONS_DIR}")
    endif()
endif()

# --- LV2 of sfizz 2 --- #
if(PLUGIN_SFIZZ2_LV2 AND NOT WIN32)
    find_package(Threads REQUIRED)
    foreach(_test lv2_plugin_test lv2_stress_test)
        add_executable(sfizz2_${_test} sfizz2/${_test}.cpp sfizz2/Lv2TestHost.h)
        target_include_directories(sfizz2_${_test} PRIVATE
            "${PROJECT_SOURCE_DIR}/plugins/sfizz2/lv2"
            "${PROJECT_SOURCE_DIR}/plugins/sfizz2/lv2/external/ardour"
            "${PROJECT_SOURCE_DIR}/plugins/sfizz2/lv2/external/mod")
        target_link_libraries(sfizz2_${_test} PRIVATE plugins::lv2 ${CMAKE_DL_LIBS} Threads::Threads)
        add_dependencies(sfizz2_${_test} sfizz2_lv2)
        add_test(NAME sfizz2_${_test} COMMAND sfizz2_${_test} "$<TARGET_FILE:sfizz2_lv2>")
    endforeach()
endif()

# --- CLAP of sfizz 2 --- #
if(PLUGIN_SFIZZ2_CLAP)
    add_executable(sfizz2_clap_plugin_test sfizz2/clap_plugin_test.cpp)
    target_include_directories(sfizz2_clap_plugin_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins/sfizz2")
    target_link_libraries(sfizz2_clap_plugin_test PRIVATE sfizz2_clap_core)
    add_test(NAME sfizz2_clap_plugin_test COMMAND sfizz2_clap_plugin_test)
endif()

# --- AU --- #
if((PLUGIN_AU OR PLUGIN_SFIZZ2_CLAP) AND APPLE)
    # macOS only creates plugins which are installed, otherwise these are skipped.
    # Both have the same codes: install one at a time, and run only its test.
    add_executable(au_sessions_test au_sessions_test.cpp)
    target_link_libraries(au_sessions_test PRIVATE
        "${APPLE_AUDIOTOOLBOX_LIBRARY}" "${APPLE_COREFOUNDATION_LIBRARY}")
    if(PLUGIN_AU)
        add_test(NAME au_sessions COMMAND au_sessions_test "${SESSIONS_DIR}")
        set_tests_properties(au_sessions PROPERTIES SKIP_RETURN_CODE 77)
    endif()
    if(PLUGIN_SFIZZ2_CLAP)
        add_test(NAME sfizz2_au_sessions COMMAND au_sessions_test "${SESSIONS_DIR}" "vst3-sfizz2/version5.resaved")
        set_tests_properties(sfizz2_au_sessions PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endif()
