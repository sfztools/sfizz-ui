# What all the plugin formats share
add_library(sfizz2_core STATIC EXCLUDE_FROM_ALL
    ControllerValues.h
    Core.cpp
    Core.h
    CoreLoading.cpp
    Host.h
    InstrumentDescription.cpp
    InstrumentDescription.h
    RMSFollower.h
    SpinMutex.h
    Types.cpp
    Types.h
)
add_library(sfizz2::core ALIAS sfizz2_core)
set_target_properties(sfizz2_core PROPERTIES CXX_STANDARD ${SFIZZ2_LV2_CXX_STANDARD})
target_link_libraries(sfizz2_core
    PUBLIC
        absl::strings
        sfizz::internal
        sfizz::sfizz
        sfizz::simde # for RMSFollower.h
    PRIVATE
        sfizz::import
)
