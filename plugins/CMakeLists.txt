# What several plugins share
add_library(plugins_common STATIC EXCLUDE_FROM_ALL
    common/plugin/FileTrie.cpp
    common/plugin/FileTrie.h
    common/plugin/Filesystem.h
    common/plugin/InstrumentDescription.cpp
    common/plugin/InstrumentDescription.h
    common/plugin/NativeHelpers.cpp
    common/plugin/NativeHelpers.h
    common/plugin/RMSFollower.h
    common/plugin/SfizzFileScan.cpp
    common/plugin/SfizzFileScan.h
    common/plugin/SfizzForeignPaths.cpp
    common/plugin/SfizzForeignPaths.h
    common/plugin/SfizzSettings.cpp
    common/plugin/SfizzSettings.h
)
add_library(plugins::common ALIAS plugins_common)
target_include_directories(plugins_common PUBLIC common)
target_link_libraries(plugins_common
    PUBLIC
        absl::strings
        sfizz::simde # for RMSFollower.h
    PRIVATE
        pugixml::pugixml
        sfizz::internal
        sfizz::sfizz
)
if(APPLE)
    target_sources(plugins_common PRIVATE
        common/plugin/NativeHelpers.mm
        common/plugin/SfizzForeignPaths.mm
        common/plugin/SfizzSettings.mm
    )
    target_compile_options(plugins_common PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(plugins_common PRIVATE "-framework Foundation")
endif()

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
