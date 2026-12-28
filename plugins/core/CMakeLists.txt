sfizz_plugins_enable_warnings()

# What the core, the plugins and the UI exchange. It does not need the synth.
add_library(sfizz2_model STATIC EXCLUDE_FROM_ALL
    InstrumentDescription.cpp
    InstrumentDescription.h
    Types.cpp
    Types.h
)
add_library(sfizz2::model ALIAS sfizz2_model)
set_target_properties(sfizz2_model PROPERTIES CXX_STANDARD ${SFIZZ2_LV2_CXX_STANDARD})
target_link_libraries(sfizz2_model PUBLIC absl::strings sfizz::messaging)

# The sampler behind all the plugin formats
add_library(sfizz2_core STATIC EXCLUDE_FROM_ALL
    ControllerValues.h
    Core.cpp
    Core.h
    CoreLoading.cpp
    DescriptionBlob.cpp
    DescriptionBlob.h
    Host.h
    KeyMap.cpp
    KeyMap.h
    LoadLog.cpp
    LoadLog.h
    RMSFollower.h
    SpinMutex.h
)
add_library(sfizz2::core ALIAS sfizz2_core)
set_target_properties(sfizz2_core PROPERTIES CXX_STANDARD ${SFIZZ2_LV2_CXX_STANDARD})
target_link_libraries(sfizz2_core
    PUBLIC
        sfizz2::model
        sfizz::internal
        sfizz::sfizz
        sfizz::simde # for RMSFollower.h
    PRIVATE
        sfizz::import
)
