# The LV2 plugin (not its UI) and what it uses stay compatible with C++17, for
# the older toolchains of some devices
set(SFIZZ2_LV2_CXX_STANDARD 17)

# What all the plugin formats share
add_library(sfizz2_core STATIC EXCLUDE_FROM_ALL
    core/Core.cpp
    core/Core.h
    core/SpinMutex.h
    ../common/plugin/InstrumentDescription.cpp
    ../common/plugin/InstrumentDescription.h
    ../common/plugin/RMSFollower.h
)
add_library(sfizz2::core ALIAS sfizz2_core)
set_target_properties(sfizz2_core PROPERTIES CXX_STANDARD ${SFIZZ2_LV2_CXX_STANDARD})
target_include_directories(sfizz2_core PUBLIC ../common)
target_link_libraries(sfizz2_core
    PUBLIC
        absl::strings
        sfizz::internal
        sfizz::sfizz
        sfizz::simde # for RMSFollower.h
    PRIVATE
        sfizz::import
)

if(SFIZZ_UI_BUILD_EDITOR)
    add_subdirectory(../common common)
    add_subdirectory(ui)
endif()

if(PLUGIN_LV2)
    add_subdirectory(lv2)
endif()

if(SFIZZ_UI_BUILD_CLAP)
    add_subdirectory(clap)
endif()
