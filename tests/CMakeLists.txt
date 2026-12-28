set(SESSIONS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/sessions")

# --- VST3 --- #

if(PLUGIN_VST3)
    # The host of the VST3 SDK
    set(_hosting_dir "${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/hosting")
    add_library(vst3_hosting STATIC
        "${_hosting_dir}/eventlist.cpp"
        "${_hosting_dir}/hostclasses.cpp"
        "${_hosting_dir}/module.cpp"
        "${_hosting_dir}/parameterchanges.cpp"
        "${_hosting_dir}/pluginterfacesupport.cpp"
        "${_hosting_dir}/processdata.cpp")
    if(WIN32)
        target_sources(vst3_hosting PRIVATE "${_hosting_dir}/module_win32.cpp")
        target_link_libraries(vst3_hosting PRIVATE ole32 shell32)
    elseif(APPLE)
        set(_module_source "${_hosting_dir}/module_mac.mm")
        target_sources(vst3_hosting PRIVATE "${_module_source}")
        set_source_files_properties("${_module_source}" PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_link_libraries(vst3_hosting PRIVATE "-framework Cocoa")
    else()
        target_sources(vst3_hosting PRIVATE "${_hosting_dir}/module_linux.cpp")
        target_link_libraries(vst3_hosting PRIVATE ${CMAKE_DL_LIBS})
    endif()
    target_link_libraries(vst3_hosting PUBLIC base-sdk-vst3)
endif()

# After the sources of the SDK
sfizz_plugins_enable_warnings()

if(PLUGIN_VST3)
    add_executable(vst3_sessions_test vst3_sessions_test.cpp)
    target_link_libraries(vst3_sessions_test PRIVATE vst3_hosting)
    target_include_directories(vst3_sessions_test SYSTEM PRIVATE "${vst3sdk_SOURCE_DIR}")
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
        add_executable(${_test} ${_test}.cpp Lv2TestHost.h)
        target_include_directories(${_test} PRIVATE
            "${PROJECT_SOURCE_DIR}/plugins/lv2"
            "${PROJECT_SOURCE_DIR}/plugins/lv2/external/ardour"
            "${PROJECT_SOURCE_DIR}/plugins/lv2/external/mod")
        target_link_libraries(${_test} PRIVATE plugins::lv2 ${CMAKE_DL_LIBS} Threads::Threads)
        if(PLUGIN_LV2_MOD)
            target_compile_definitions(${_test} PRIVATE SFIZZ2_TEST_MOD)
        elseif(SFIZZ_PLUGINS_BUILD_EDITOR) # as the plugin
            target_compile_definitions(${_test} PRIVATE SFIZZ2_LOCATE_FILES)
        endif()
        add_dependencies(${_test} sfizz2_lv2)
        add_test(NAME ${_test} COMMAND ${_test} "$<TARGET_FILE:sfizz2_lv2>")
    endforeach()
endif()

# --- Core --- #
if(SFIZZ_PLUGINS_BUILD_CLAP OR PLUGIN_LV2)
    add_executable(load_problems_test load_problems_test.cpp)
    target_include_directories(load_problems_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(load_problems_test PRIVATE sfizz2::core)
    add_test(NAME load_problems COMMAND load_problems_test)

    add_executable(key_map_test key_map_test.cpp)
    target_include_directories(key_map_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(key_map_test PRIVATE sfizz2::core)
    add_test(NAME key_map COMMAND key_map_test)

    find_package(Threads REQUIRED)
    add_executable(session_loading_test session_loading_test.cpp)
    target_include_directories(session_loading_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(session_loading_test PRIVATE sfizz2::core Threads::Threads)
    add_test(NAME session_loading COMMAND session_loading_test)
endif()

# --- UI --- #
add_executable(keyboard_layout_test keyboard_layout_test.cpp)
target_include_directories(keyboard_layout_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
add_test(NAME keyboard_layout COMMAND keyboard_layout_test)

add_executable(computer_keyboard_test computer_keyboard_test.cpp)
target_include_directories(computer_keyboard_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
add_test(NAME computer_keyboard COMMAND computer_keyboard_test)

if(TARGET sfizz2::desktop) # not for MOD devices
    find_package(Threads REQUIRED)
    add_executable(instrument_library_test instrument_library_test.cpp
        "${PROJECT_SOURCE_DIR}/plugins/ui/Files.cpp"
        "${PROJECT_SOURCE_DIR}/plugins/ui/InstrumentLibrary.cpp"
    )
    target_include_directories(instrument_library_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(instrument_library_test PRIVATE sfizz2::desktop Threads::Threads)
    add_test(NAME instrument_library COMMAND instrument_library_test)
endif()

if(APPLE)
    add_executable(file_dialog_test file_dialog_test.mm)
    target_include_directories(file_dialog_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_compile_options(file_dialog_test PRIVATE -fobjc-arc)
    target_link_libraries(file_dialog_test PRIVATE sfizz2::desktop "-framework AppKit")
    add_test(NAME file_dialog COMMAND file_dialog_test)
    set_tests_properties(file_dialog PROPERTIES SKIP_RETURN_CODE 77)
endif()

# --- CLAP --- #
if(SFIZZ_PLUGINS_BUILD_CLAP)
    add_executable(clap_plugin_test clap_plugin_test.cpp)
    target_include_directories(clap_plugin_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(clap_plugin_test PRIVATE sfizz2_clap_core sfizz2::desktop)
    add_test(NAME clap_plugin_test COMMAND clap_plugin_test)
endif()

# --- Standalone application --- #
if(SFIZZ_PLUGINS_STANDALONE)
    add_executable(standalone_test standalone_test.cpp)
    target_include_directories(standalone_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(standalone_test PRIVATE sfizz2_standalone_core sfizz2::desktop)
    add_test(NAME standalone_test COMMAND standalone_test)

    add_executable(midi_test midi_test.cpp)
    target_include_directories(midi_test PRIVATE "${PROJECT_SOURCE_DIR}/plugins")
    target_link_libraries(midi_test PRIVATE sfizz2_libremidi sfizz2_standalone_core)
    add_test(NAME midi_test COMMAND midi_test)
    set_tests_properties(midi_test PROPERTIES SKIP_RETURN_CODE 77)

    # Opens the window, on a screen of its own
    find_program(XVFB_RUN xvfb-run)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND XVFB_RUN)
        find_package(X11 REQUIRED)
        find_package(Threads REQUIRED)
        add_library(x11_event_race MODULE x11_event_race.cpp)
        target_link_libraries(x11_event_race PRIVATE X11::X11 Threads::Threads ${CMAKE_DL_LIBS})
        add_test(NAME x11_event_race COMMAND "${XVFB_RUN}" -a
            "${CMAKE_COMMAND}" -E env
            "LD_PRELOAD=$<TARGET_FILE:x11_event_race>"
            "XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/x11_event_race"
            "${PROJECT_SOURCE_DIR}/scripts/check-standalone.sh" "$<TARGET_FILE:sfizz2_standalone>")
        set_tests_properties(x11_event_race PROPERTIES TIMEOUT 60)
    endif()
endif()

# --- AU --- #
if(PLUGIN_AU)
    # macOS only creates plugins which are installed, otherwise this is skipped.
    add_executable(au_sessions_test au_sessions_test.cpp)
    target_link_libraries(au_sessions_test PRIVATE
        "-framework AudioToolbox" "-framework CoreFoundation")
    add_test(NAME au_sessions COMMAND au_sessions_test "${SESSIONS_DIR}")
    set_tests_properties(au_sessions PROPERTIES SKIP_RETURN_CODE 77)
endif()
