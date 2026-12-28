sfizz_plugins_enable_warnings()

set(SFIZZ2_UI_RESOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-Medium.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-SemiBold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/flask.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/logo.png"
)
add_embedded_resources(sfizz2_resources "sfizz2_resources.h" "resources" "${SFIZZ2_UI_RESOURCES}")

find_package(Threads REQUIRED)
add_library(sfizz2_ui STATIC EXCLUDE_FROM_ALL
    Browser.cpp
    Browser.h
    ComputerKeyboard.h
    ControlsPanel.cpp
    Editor.cpp
    Editor.h
    EditorHost.h
    Files.cpp
    Files.h
    InstrumentLibrary.cpp
    InstrumentLibrary.h
    KeyboardLayout.h
    Keys.cpp
    Panels.h
    Problems.cpp
    Problems.h
    SettingsPanel.cpp
    Theme.cpp
    Theme.h
    TitleBar.cpp
    Widgets.cpp
    Widgets.h
)
add_library(sfizz2::ui ALIAS sfizz2_ui)
target_include_directories(sfizz2_ui SYSTEM PRIVATE "${visage_SOURCE_DIR}/visage_graphics/third_party")
target_link_libraries(sfizz2_ui
    PUBLIC
        sfizz2::model
    PRIVATE
        plugins::version
        pugixml::pugixml
        sfizz2::desktop
        sfizz2_resources
        visage
        Threads::Threads
)
