# What all the plugin formats share
add_library(sfizz2_core STATIC EXCLUDE_FROM_ALL
    core/Core.h
    core/Core.cpp
    core/SpinMutex.h
)
add_library(sfizz2::core ALIAS sfizz2_core)
set_target_properties(sfizz2_core PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
)
target_link_libraries(sfizz2_core
    PUBLIC
        plugins::common
        sfizz::internal
        sfizz::sfizz
    PRIVATE
        sfizz::import
)

if(SFIZZ_UI_BUILD_CLAP OR PLUGIN_LV2_UI)
    add_subdirectory(ui)
endif()

if(PLUGIN_LV2)
    add_subdirectory(lv2)
endif()

if(SFIZZ_UI_BUILD_CLAP)
    add_subdirectory(clap)
endif()

if(SFIZZ_UI_STANDALONE)
    add_subdirectory(standalone)
endif()
