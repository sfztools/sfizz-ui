set(SESSIONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/sessions")

# --- VST3 --- #

if(PLUGIN_VST3)
    set(_hosting_dir "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting")
    add_executable(vst3_sessions_test
        vst3_sessions_test.cpp
        "${_hosting_dir}/hostclasses.cpp"
        "${_hosting_dir}/module.cpp"
        "${_hosting_dir}/pluginterfacesupport.cpp")
    if(WIN32)
        target_sources(vst3_sessions_test PRIVATE "${_hosting_dir}/module_win32.cpp")
        target_link_libraries(vst3_sessions_test PRIVATE ole32 shell32)
    elseif(APPLE)
        set(_module_source "${_hosting_dir}/module_mac.mm")
        target_sources(vst3_sessions_test PRIVATE "${_module_source}")
        set_source_files_properties("${_module_source}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_link_libraries(vst3_sessions_test PRIVATE "${APPLE_COCOA_LIBRARY}")
    else()
        target_sources(vst3_sessions_test PRIVATE "${_hosting_dir}/module_linux.cpp")
        target_link_libraries(vst3_sessions_test PRIVATE ${CMAKE_DL_LIBS})
    endif()
    target_link_libraries(vst3_sessions_test PRIVATE base-sdk-vst3)
    add_dependencies(vst3_sessions_test sfizz2_vst3)
    add_test(NAME vst3_sessions
        COMMAND vst3_sessions_test "${PROJECT_BINARY_DIR}/sfizz.vst3" "${SESSIONS_DIR}")
endif()

# --- LV2 --- #
if(PLUGIN_LV2 AND NOT PLUGIN_LV2_MOD AND NOT WIN32 AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LILV REQUIRED IMPORTED_TARGET lilv-0)
    add_executable(lv2_sessions_test lv2_sessions_test.cpp)
    target_link_libraries(lv2_sessions_test PRIVATE PkgConfig::LILV)
    add_dependencies(lv2_sessions_test sfizz2_lv2)
    add_test(NAME lv2_sessions
        COMMAND lv2_sessions_test "${PROJECT_BINARY_DIR}/sfizz.lv2" "${SESSIONS_DIR}")
endif()

if(PLUGIN_LV2 AND NOT WIN32)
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

# --- CLAP --- #
if(SFIZZ_UI_BUILD_CLAP)
    add_executable(sfizz2_clap_plugin_test sfizz2/clap_plugin_test.cpp)
    target_include_directories(sfizz2_clap_plugin_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins/sfizz2")
    target_link_libraries(sfizz2_clap_plugin_test PRIVATE sfizz2_clap_core)
    add_test(NAME sfizz2_clap_plugin_test COMMAND sfizz2_clap_plugin_test)
endif()

# --- Standalone application --- #
if(SFIZZ_UI_STANDALONE)
    add_executable(sfizz2_standalone_test sfizz2/standalone_test.cpp)
    target_include_directories(sfizz2_standalone_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins/sfizz2")
    target_link_libraries(sfizz2_standalone_test PRIVATE sfizz2_standalone_core)
    add_test(NAME sfizz2_standalone_test COMMAND sfizz2_standalone_test)

    add_executable(sfizz2_midi_test sfizz2/midi_test.cpp)
    set_target_properties(sfizz2_midi_test PROPERTIES CXX_STANDARD 20)
    target_include_directories(sfizz2_midi_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins/sfizz2")
    target_link_libraries(sfizz2_midi_test PRIVATE sfizz2_midi sfizz2_libremidi)
    add_test(NAME sfizz2_midi_test COMMAND sfizz2_midi_test)
    set_tests_properties(sfizz2_midi_test PROPERTIES SKIP_RETURN_CODE 77)
endif()

# --- AU --- #
if(PLUGIN_AU)
    # macOS only creates plugins which are installed, otherwise this is skipped.
    add_executable(au_sessions_test au_sessions_test.cpp)
    target_link_libraries(au_sessions_test PRIVATE
        "${APPLE_AUDIOTOOLBOX_LIBRARY}" "${APPLE_COREFOUNDATION_LIBRARY}")
    add_test(NAME au_sessions COMMAND au_sessions_test "${SESSIONS_DIR}")
    set_tests_properties(au_sessions PROPERTIES SKIP_RETURN_CODE 77)
endif()
