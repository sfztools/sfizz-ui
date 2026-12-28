sfizz_plugins_enable_warnings()

# The settings, and the folders of the instruments. The LV2 plugin uses this without
# its UI, so it doesn't depend on the libraries of the desktop.
add_library(sfizz2_files STATIC EXCLUDE_FROM_ALL
    FileTrie.cpp
    FileTrie.h
    Filesystem.h
    LocateFile.cpp
    LocateFile.h
    NativeHelpers.cpp
    NativeHelpers.h
    SfizzFileScan.cpp
    SfizzFileScan.h
    SfizzForeignPaths.cpp
    SfizzForeignPaths.h
    SfizzSettings.cpp
    SfizzSettings.h
)
add_library(sfizz2::files ALIAS sfizz2_files)
target_link_libraries(sfizz2_files
    PUBLIC
        absl::span
        absl::strings
    PRIVATE
        pugixml::pugixml
)
if(APPLE)
    target_sources(sfizz2_files PRIVATE
        NativeHelpers.mm
        SfizzForeignPaths.mm
        SfizzSettings.mm
    )
    target_compile_options(sfizz2_files PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(sfizz2_files PRIVATE "-framework Foundation")
elseif(WIN32)
    target_link_libraries(sfizz2_files PRIVATE ole32 shell32 uuid)
endif()

# The dialogs, and what else depends on the desktop
add_library(sfizz2_desktop STATIC EXCLUDE_FROM_ALL Desktop.h)
add_library(sfizz2::desktop ALIAS sfizz2_desktop)
target_link_libraries(sfizz2_desktop PUBLIC sfizz2::files)
if(APPLE)
    target_sources(sfizz2_desktop PRIVATE Desktop.mm)
    target_compile_options(sfizz2_desktop PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(sfizz2_desktop PRIVATE "-framework AppKit" "-framework CoreServices" "-framework Foundation")
else()
    target_sources(sfizz2_desktop PRIVATE Desktop.cpp)
endif()
if(WIN32)
    target_link_libraries(sfizz2_desktop PRIVATE ole32 shell32 uuid)
elseif(NOT APPLE)
    # File dialogs of the desktop. Only the headers are needed, since the
    # library is loaded at run time.
    find_package(X11 REQUIRED)
    find_package(PkgConfig)
    if(PkgConfig_FOUND)
        pkg_check_modules(DBUS dbus-1)
    endif()
    if(DBUS_FOUND)
        target_sources(sfizz2_desktop PRIVATE Portal.cpp Portal.h)
        target_compile_definitions(sfizz2_desktop PUBLIC SFIZZ2_HAS_PORTAL)
        target_include_directories(sfizz2_desktop SYSTEM PRIVATE ${DBUS_INCLUDE_DIRS})
        target_link_libraries(sfizz2_desktop PRIVATE X11::xcb ${CMAKE_DL_LIBS})
    else()
        message(WARNING "Without the headers of D-Bus (libdbus-1-dev or dbus-devel), the UI needs zenity or kdialog for its file dialogs")
    endif()
endif()
