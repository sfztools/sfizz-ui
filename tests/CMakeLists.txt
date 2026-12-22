set(SESSIONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/sessions")

# --- VST3 --- #
if(PLUGIN_VST3)
    get_target_property(_vst3sdk_dir vst3sdk INTERFACE_INCLUDE_DIRECTORIES)
    set(_hosting_dir "${_vst3sdk_dir}/public.sdk/source/vst/hosting")
    add_executable(vst3_sessions_test vst3_sessions_test.cpp
        "${_hosting_dir}/module.cpp")
    if(WIN32)
        target_sources(vst3_sessions_test PRIVATE
            "${_hosting_dir}/module_win32.cpp")
        target_link_libraries(vst3_sessions_test PRIVATE ole32 shell32)
    elseif(APPLE)
        set(_module_source "${_hosting_dir}/module_mac.mm")
        target_sources(vst3_sessions_test PRIVATE "${_module_source}")
        set_source_files_properties("${_module_source}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_link_libraries(vst3_sessions_test PRIVATE "${APPLE_COCOA_LIBRARY}")
    else()
        target_sources(vst3_sessions_test PRIVATE
            "${_hosting_dir}/module_linux.cpp")
        target_link_libraries(vst3_sessions_test PRIVATE ${CMAKE_DL_LIBS})
    endif()
    target_link_libraries(vst3_sessions_test PRIVATE vst3sdk_hosting)
    add_dependencies(vst3_sessions_test plugins_vst3)
    add_test(NAME vst3_sessions
        COMMAND vst3_sessions_test "${PROJECT_BINARY_DIR}/${PROJECT_NAME}.vst3" "${SESSIONS_DIR}")
endif()

# --- LV2 --- #
if(PLUGIN_LV2 AND NOT WIN32 AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LILV REQUIRED IMPORTED_TARGET lilv-0)
    add_executable(lv2_sessions_test lv2_sessions_test.cpp)
    target_link_libraries(lv2_sessions_test PRIVATE PkgConfig::LILV)
    add_dependencies(lv2_sessions_test plugins_lv2)
    add_test(NAME lv2_sessions
        COMMAND lv2_sessions_test "${PROJECT_BINARY_DIR}/${PROJECT_NAME}.lv2" "${SESSIONS_DIR}")
endif()

# --- AU --- #
if(PLUGIN_AU AND APPLE)
    # macOS only creates plugins which are installed, otherwise this is skipped
    add_executable(au_sessions_test au_sessions_test.cpp)
    target_link_libraries(au_sessions_test PRIVATE
        "${APPLE_AUDIOTOOLBOX_LIBRARY}" "${APPLE_COREFOUNDATION_LIBRARY}")
    add_test(NAME au_sessions COMMAND au_sessions_test "${SESSIONS_DIR}")
    set_tests_properties(au_sessions PROPERTIES SKIP_RETURN_CODE 77)
endif()
