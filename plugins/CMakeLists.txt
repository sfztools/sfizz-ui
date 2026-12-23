# The version, with the commit in the development builds
add_custom_target(generate_plugins_version
    COMMAND
        "${CMAKE_COMMAND}"
        "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
        "-DOUTPUT_FILE=${PROJECT_BINARY_DIR}/PluginVersion.c"
        "-DVERSION=${PROJECT_VERSION}"
        "-P" "${PROJECT_SOURCE_DIR}/cmake/PluginVersion.cmake"
    BYPRODUCTS
        "${PROJECT_BINARY_DIR}/PluginVersion.c"
)
add_library(plugins_version STATIC EXCLUDE_FROM_ALL
    version/PluginVersion.h
    "${PROJECT_BINARY_DIR}/PluginVersion.c"
)
add_library(plugins::version ALIAS plugins_version)
target_include_directories(plugins_version PUBLIC version)
add_dependencies(plugins_version generate_plugins_version)

if(PLUGIN_LV2 OR SFIZZ_UI_BUILD_CLAP)
    add_subdirectory(sfizz2)
endif()

if(PLUGIN_PUREDATA)
    add_subdirectory(puredata)
endif()
