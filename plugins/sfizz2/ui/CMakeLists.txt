set(SFIZZ2_UI_PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    OBJCXX_VISIBILITY_PRESET hidden
)

# Files, themes and dialogs. In C++17 as the rest, since the strings of
# std::filesystem are different in C++20.
add_library(sfizz2_ui_support STATIC EXCLUDE_FROM_ALL
    Desktop.h
    Files.cpp
    Files.h
    Theme.cpp
    Theme.h
)
set_target_properties(sfizz2_ui_support PROPERTIES ${SFIZZ2_UI_PROPERTIES})
target_link_libraries(sfizz2_ui_support PRIVATE plugins::common pugixml::pugixml)
if(APPLE)
    target_sources(sfizz2_ui_support PRIVATE Desktop.mm)
    target_compile_options(sfizz2_ui_support PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(sfizz2_ui_support PRIVATE "-framework AppKit" "-framework CoreServices")
else()
    target_sources(sfizz2_ui_support PRIVATE Desktop.cpp)
    if(WIN32)
        target_link_libraries(sfizz2_ui_support PRIVATE ole32 shell32 uuid)
    else()
        # File dialogs of the desktop. Only the headers are needed, since the
        # library is loaded at run time.
        find_package(PkgConfig)
        find_package(X11 REQUIRED)
        if(PkgConfig_FOUND)
            pkg_check_modules(DBUS dbus-1)
        endif()
        if(DBUS_FOUND)
            target_sources(sfizz2_ui_support PRIVATE Portal.cpp Portal.h)
            target_compile_definitions(sfizz2_ui_support PRIVATE SFIZZ2_HAS_PORTAL)
            target_include_directories(sfizz2_ui_support SYSTEM PRIVATE ${DBUS_INCLUDE_DIRS})
            target_link_libraries(sfizz2_ui_support PRIVATE X11::X11 ${CMAKE_DL_LIBS})
        else()
            message(WARNING "Without the headers of D-Bus (libdbus-1-dev or dbus-devel), the UI needs zenity or kdialog for its file dialogs")
        endif()
    endif()
endif()

set(SFIZZ2_UI_RESOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-Regular.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-Medium.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/IBMPlexSans-SemiBold.ttf"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/flask.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/logo.png"
)
add_embedded_resources(sfizz2_resources "sfizz2_resources.h" "resources" "${SFIZZ2_UI_RESOURCES}")

add_library(sfizz2_ui STATIC EXCLUDE_FROM_ALL
    ControlsPanel.cpp
    Editor.cpp
    Editor.h
    EditorHost.h
    Keys.cpp
    Panels.h
    SettingsPanel.cpp
    TitleBar.cpp
    Widgets.cpp
    Widgets.h
)
add_library(sfizz2::ui ALIAS sfizz2_ui)
set_target_properties(sfizz2_ui PROPERTIES ${SFIZZ2_UI_PROPERTIES} CXX_STANDARD 20)
target_include_directories(sfizz2_ui SYSTEM PRIVATE "${visage_SOURCE_DIR}/visage_graphics/third_party")
target_compile_definitions(sfizz2_ui PRIVATE "SFIZZ2_VERSION=\"2.0.0\"")
if(MSVC)
    target_compile_options(sfizz2_ui PRIVATE /utf-8)
endif()
target_link_libraries(sfizz2_ui
    PUBLIC
        sfizz2::core
    PRIVATE
        sfizz2_ui_support
        sfizz2_resources
        visage
)
