# The versions, with the commit in the development builds
if(libsfizz_SOURCE_DIR)
    get_directory_property(_engine_version DIRECTORY "${libsfizz_SOURCE_DIR}" DEFINITION PROJECT_VERSION)
else() # installed
    set(_engine_version "${sfizz_VERSION}")
endif()
add_custom_target(generate_plugins_version
    COMMAND
        "${CMAKE_COMMAND}"
        "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DOUTPUT_FILE=${PROJECT_BINARY_DIR}/PluginVersion.c"
        "-DVERSION=${PROJECT_VERSION}"
        "-DENGINE_SOURCE_DIR=${libsfizz_SOURCE_DIR}"
        "-DENGINE_VERSION=${_engine_version}"
        "-P" "${PROJECT_SOURCE_DIR}/cmake/PluginVersion.cmake"
    BYPRODUCTS
        "${PROJECT_BINARY_DIR}/PluginVersion.c"
)
add_library(plugins_version STATIC EXCLUDE_FROM_ALL
    core/PluginVersion.h
    "${PROJECT_BINARY_DIR}/PluginVersion.c"
)
add_library(plugins::version ALIAS plugins_version)
target_include_directories(plugins_version PRIVATE core)
add_dependencies(plugins_version generate_plugins_version)

# The LV2 plugin (not its UI) and what it uses stay compatible with C++17, for
# the toolchain of MOD devices, which has GCC 9
set(SFIZZ2_LV2_CXX_STANDARD 17)

add_subdirectory(core)
if(SFIZZ_PLUGINS_BUILD_EDITOR)
    add_subdirectory(platform)
    add_subdirectory(ui)
endif()
if(SFIZZ_PLUGINS_BUILD_CLAP)
    add_subdirectory(clap)
endif()
if(PLUGIN_LV2)
    add_subdirectory(lv2)
endif()
if(PLUGIN_PUREDATA)
    add_subdirectory(puredata)
endif()
if(SFIZZ_PLUGINS_STANDALONE)
    add_subdirectory(standalone)
endif()
