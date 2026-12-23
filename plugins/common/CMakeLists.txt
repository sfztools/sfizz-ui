# What depends on the system: settings, folders, dialogs
add_library(sfizz2_platform STATIC EXCLUDE_FROM_ALL
    ../sfizz2/ui/Desktop.h
    plugin/FileTrie.cpp
    plugin/FileTrie.h
    plugin/Filesystem.h
    plugin/NativeHelpers.cpp
    plugin/NativeHelpers.h
    plugin/SfizzFileScan.cpp
    plugin/SfizzFileScan.h
    plugin/SfizzForeignPaths.cpp
    plugin/SfizzForeignPaths.h
    plugin/SfizzSettings.cpp
    plugin/SfizzSettings.h
)
add_library(sfizz2::platform ALIAS sfizz2_platform)
target_include_directories(sfizz2_platform PUBLIC .)
target_link_libraries(sfizz2_platform
    PUBLIC
        absl::span
        absl::strings
    PRIVATE
        pugixml::pugixml
)

if(APPLE)
    target_sources(sfizz2_platform PRIVATE
        ../sfizz2/ui/Desktop.mm
        plugin/NativeHelpers.mm
        plugin/SfizzForeignPaths.mm
        plugin/SfizzSettings.mm
    )
    target_compile_options(sfizz2_platform PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(sfizz2_platform PRIVATE "-framework AppKit" "-framework CoreServices" "-framework Foundation")
else()
    target_sources(sfizz2_platform PRIVATE ../sfizz2/ui/Desktop.cpp)
endif()
if(WIN32)
    target_link_libraries(sfizz2_platform PRIVATE ole32 shell32 uuid)
elseif(NOT APPLE)
    # File dialogs of the desktop. Only the headers are needed, since the
    # library is loaded at run time.
    find_package(X11 REQUIRED)
    find_package(PkgConfig)
    if(PkgConfig_FOUND)
        pkg_check_modules(DBUS dbus-1)
    endif()
    if(DBUS_FOUND)
        target_sources(sfizz2_platform PRIVATE ../sfizz2/ui/Portal.cpp ../sfizz2/ui/Portal.h)
        target_compile_definitions(sfizz2_platform PRIVATE SFIZZ2_HAS_PORTAL)
        target_include_directories(sfizz2_platform SYSTEM PRIVATE ${DBUS_INCLUDE_DIRS})
        target_link_libraries(sfizz2_platform PRIVATE X11::xcb ${CMAKE_DL_LIBS})
    else()
        message(WARNING "Without the headers of D-Bus (libdbus-1-dev or dbus-devel), the UI needs zenity or kdialog for its file dialogs")
    endif()
endif()
