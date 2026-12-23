# --- Audio and MIDI

find_package(Threads REQUIRED)

add_library(sfizz2_miniaudio STATIC EXCLUDE_FROM_ALL miniaudio.c miniaudio_config.h)
target_include_directories(sfizz2_miniaudio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
# It loads the libraries of the system when it runs
target_link_libraries(sfizz2_miniaudio PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(sfizz2_miniaudio PRIVATE m)
endif()

# Its own CMake project would download more
add_library(sfizz2_libremidi INTERFACE)
target_include_directories(sfizz2_libremidi SYSTEM INTERFACE "${libremidi_SOURCE_DIR}/include")
target_compile_definitions(sfizz2_libremidi INTERFACE LIBREMIDI_HEADER_ONLY)
target_link_libraries(sfizz2_libremidi INTERFACE Threads::Threads)
if(APPLE)
    target_compile_definitions(sfizz2_libremidi INTERFACE LIBREMIDI_COREMIDI)
    target_link_libraries(sfizz2_libremidi INTERFACE
        "-framework CoreMIDI" "-framework CoreAudio" "-framework CoreFoundation")
elseif(WIN32)
    target_compile_definitions(sfizz2_libremidi INTERFACE LIBREMIDI_WINMM UNICODE _UNICODE)
    target_link_libraries(sfizz2_libremidi INTERFACE winmm)
else()
    # Only the headers are needed, since the library is loaded at run time
    find_package(ALSA)
    if(ALSA_FOUND)
        target_compile_definitions(sfizz2_libremidi INTERFACE LIBREMIDI_ALSA)
        target_include_directories(sfizz2_libremidi SYSTEM INTERFACE ${ALSA_INCLUDE_DIRS})
        target_link_libraries(sfizz2_libremidi INTERFACE ${CMAKE_DL_LIBS})
    else()
        message(WARNING "Without the headers of ALSA (libasound2-dev or alsa-lib-devel), the standalone application has no MIDI")
    endif()
endif()

# In C++20 for libremidi, unlike the rest
add_library(sfizz2_midi STATIC EXCLUDE_FROM_ALL Midi.cpp Midi.h)
set_target_properties(sfizz2_midi PROPERTIES CXX_STANDARD 20)
target_link_libraries(sfizz2_midi PRIVATE sfizz2_libremidi)

# --- Application

# What the tests use too
add_library(sfizz2_standalone_core STATIC EXCLUDE_FROM_ALL
    App.cpp
    App.h
    Audio.cpp
    Audio.h
)
target_include_directories(sfizz2_standalone_core SYSTEM PRIVATE "${clap-helpers_SOURCE_DIR}/include")
target_link_libraries(sfizz2_standalone_core
    PUBLIC
        sfizz2_clap_core
        sfizz2_midi
    PRIVATE
        plugins::git_build_id
        sfizz2_miniaudio
)

add_executable(sfizz2_standalone main.cpp Platform.cpp Platform.h)
target_link_libraries(sfizz2_standalone PRIVATE
    plugins::git_build_id
    sfizz2_standalone_core
    sfizz2::ui
)
set(_resources "${CMAKE_CURRENT_SOURCE_DIR}/resources")
set_target_properties(sfizz2_standalone PROPERTIES
    OUTPUT_NAME "sfizz"
    PDB_NAME "sfizz_standalone" # not the one of the CLAP plugin
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
# The same place whatever the generator and the configuration
foreach(_config Debug Release ${CMAKE_BUILD_TYPE} ${CMAKE_CONFIGURATION_TYPES})
    string(TOUPPER "${_config}" _config)
    set_property(TARGET sfizz2_standalone PROPERTY RUNTIME_OUTPUT_DIRECTORY_${_config} "${PROJECT_BINARY_DIR}")
endforeach()

if(APPLE)
    target_sources(sfizz2_standalone PRIVATE Platform.mm "${_resources}/sfizz.icns")
    set_source_files_properties(Platform.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    set_source_files_properties("${_resources}/sfizz.icns" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_link_libraries(sfizz2_standalone PRIVATE "-framework AppKit")
    set_target_properties(sfizz2_standalone PROPERTIES
        MACOSX_BUNDLE ON
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in")
elseif(WIN32)
    target_sources(sfizz2_standalone PRIVATE "${_resources}/sfizz.rc")
    target_link_libraries(sfizz2_standalone PRIVATE shell32 user32)
    set_target_properties(sfizz2_standalone PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(sfizz2_standalone PRIVATE "/ENTRY:mainCRTStartup")
    endif()
    if(MINGW)
        target_link_options(sfizz2_standalone PRIVATE "-static")
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(sfizz2_standalone PRIVATE -static-libstdc++ -static-libgcc)
endif()
sfizz_enable_lto_if_needed(sfizz2_standalone)

# --- Installation

if(APPLE)
    set(STANDALONE_INSTALL_DIR "$ENV{HOME}/Applications" CACHE STRING
        "Install destination for the standalone application")
    install(TARGETS sfizz2_standalone BUNDLE DESTINATION "${STANDALONE_INSTALL_DIR}"
        COMPONENT "standalone")
elseif(NOT MSVC)
    install(TARGETS sfizz2_standalone RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        COMPONENT "standalone")
    install(FILES "${_resources}/sfizz.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
        COMPONENT "standalone")
    install(FILES "${_resources}/sfizz.png" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps"
        COMPONENT "standalone")
endif()
