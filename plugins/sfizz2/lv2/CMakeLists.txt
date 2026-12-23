include(LV2Config)

set(SFIZZ2_URI "https://sfztools.github.io/plugins/sfizz-2")
set(SFIZZ1_URI "http://sfztools.github.io/sfizz")

# To be increased with each release, and when the Turtle files change. The minor
# version is odd during the development.
set(SFIZZ2_LV2_VERSION_MINOR 1)
set(SFIZZ2_LV2_VERSION_MICRO 1)
# Higher than the last release of sfizz 1, so that hosts prefer this bundle.
set(SFIZZ1_LV2_VERSION_MINOR 11)
set(SFIZZ1_LV2_VERSION_MICRO 1)

set(SFIZZ2_BUNDLE_DIR "${PROJECT_BINARY_DIR}/sfizz.lv2")

# --- Plugin

add_library(sfizz2_lv2 MODULE
    Lv2Plugin.cpp
    Lv2Ids.h
    Ports.h
    InlineDisplay.cpp
    InlineDisplay.h
    ModHmi.cpp
    ModHmi.h
)
target_include_directories(sfizz2_lv2 PRIVATE external/ardour external/mod)
target_link_libraries(sfizz2_lv2 PRIVATE sfizz2::core plugins::lv2)
set_target_properties(sfizz2_lv2 PROPERTIES
    PREFIX ""
    OUTPUT_NAME "sfizz"
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    LIBRARY_OUTPUT_DIRECTORY "${SFIZZ2_BUNDLE_DIR}/Contents/Binary/$<0:>"
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(_version_script "${CMAKE_CURRENT_SOURCE_DIR}/lv2.version")
    target_link_options(sfizz2_lv2 PRIVATE "-Wl,--version-script=${_version_script}")
    set_target_properties(sfizz2_lv2 PROPERTIES LINK_DEPENDS "${_version_script}")
endif()
if(MINGW)
    target_link_options(sfizz2_lv2 PRIVATE "-static")
endif()
sfizz_enable_lto_if_needed(sfizz2_lv2)

# --- UI

set(SFIZZ2_LV2_UI OFF)
if(PLUGIN_LV2_UI AND NOT PLUGIN_LV2_MOD)
    set(SFIZZ2_LV2_UI ON)
endif()

if(SFIZZ2_LV2_UI)
    add_library(sfizz2_lv2_ui MODULE Lv2Ui.cpp Lv2Ids.h Ports.h)
    target_link_libraries(sfizz2_lv2_ui PRIVATE sfizz2::ui plugins::common plugins::lv2)
    set_target_properties(sfizz2_lv2_ui PROPERTIES
        PREFIX ""
        OUTPUT_NAME "sfizz_ui"
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        LIBRARY_OUTPUT_DIRECTORY "${SFIZZ2_BUNDLE_DIR}/Contents/Binary/$<0:>"
    )
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(_version_script "${CMAKE_CURRENT_SOURCE_DIR}/lv2ui.version")
        target_link_options(sfizz2_lv2_ui PRIVATE "-Wl,--version-script=${_version_script}"
            -static-libstdc++ -static-libgcc)
        set_target_properties(sfizz2_lv2_ui PROPERTIES LINK_DEPENDS "${_version_script}")
    endif()
    if(MINGW)
        target_link_options(sfizz2_lv2_ui PRIVATE "-static")
    endif()
    sfizz_enable_lto_if_needed(sfizz2_lv2_ui)
endif()

# --- Turtle files

set(UI_LINK "")
if(SFIZZ2_LV2_UI)
    set(UI_LINK "ui:ui <${SFIZZ2_URI}#ui> ;")
endif()

# Configure ttl/<template> into the variable <var>
function(configure_ttl var template)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/ttl/${template}" _text)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "ttl/${template}")
    string(CONFIGURE "${_text}" _text @ONLY)
    set(${var} "${_text}" PARENT_SCOPE)
endfunction()

# Append a plugin with the given number of stereo outputs
function(add_sfizz2_ttl PLUGIN_URI PLUGIN_NAME PLUGIN_COMMENT num_outputs)
    set(OUTPUT_GROUPS "${OUTPUT_GROUPS}")
    set(AUDIO_PORTS "")
    set(_port 2) # after the two event ports
    foreach(_i RANGE 1 ${num_outputs})
        if(num_outputs EQUAL 1)
            set(_group "stereo_output")
            set(_name "Stereo Output")
            set(_symbol "out")
            set(_suffix "")
        else()
            set(_group "output_${_i}")
            set(_name "Output ${_i}")
            set(_symbol "out_${_i}")
            set(_suffix " ${_i}")
        endif()
        string(APPEND OUTPUT_GROUPS "<${SFIZZ2_URI}#${_group}>
    a pg:StereoGroup, pg:OutputGroup ;
    lv2:symbol \"${_group}\" ;
    lv2:name \"${_name}\" .

")
        set(_optional "")
        if(_i GREATER 1)
            set(_optional "        lv2:portProperty lv2:connectionOptional ;\n")
        endif()
        foreach(_side Left Right)
            string(TOLOWER "${_side}" _designation)
            string(SUBSTRING "${_side}" 0 1 _letter)
            string(APPEND AUDIO_PORTS "    ] , [
        a lv2:AudioPort, lv2:OutputPort ;
        lv2:index ${_port} ;
        lv2:symbol \"${_symbol}_${_designation}\" ;
        lv2:name \"${_side} Output${_suffix}\" ;
        lv2:shortName \"Out${_suffix} ${_letter}\" ;
        pg:group <${SFIZZ2_URI}#${_group}> ;
        lv2:designation pg:${_designation} ;
${_optional}")
            math(EXPR _port "${_port}+1")
        endforeach()
        if(_i EQUAL 1)
            set(MAIN_OUTPUT "${_group}") # used by the template
        endif()
    endforeach()

    foreach(_i RANGE 12)
        math(EXPR INDEX_${_i} "${_port}+${_i}")
    endforeach()
    configure_ttl(CONTROL_PORTS controls.ttl.in)
    configure_ttl(_plugin plugin.ttl.in)
    set(SFIZZ2_PLUGINS "${SFIZZ2_PLUGINS}${_plugin}" PARENT_SCOPE)
    set(OUTPUT_GROUPS "${OUTPUT_GROUPS}" PARENT_SCOPE)
endfunction()

# Write the parameters of the controllers from <first>, for some plugins
function(write_controllers_ttl file namespace first)
    set(_text "@prefix atom:  <http://lv2plug.in/ns/ext/atom#> .
@prefix lv2:   <http://lv2plug.in/ns/lv2core#> .
@prefix patch: <http://lv2plug.in/ns/ext/patch#> .
@prefix rdfs:  <http://www.w3.org/2000/01/rdf-schema#> .
")
    set(_list "")
    math(EXPR _last "${MIDI_CC_COUNT}-1")
    foreach(_i RANGE ${first} ${_last})
        string_left_pad(_number "${_i}" 3 0)
        string(APPEND _text "
<${namespace}#cc${_number}>
    a lv2:Parameter ;
    rdfs:label \"Controller ${_i}\" ;
    rdfs:range atom:Float ;
    lv2:minimum 0.0 ;
    lv2:maximum 1.0 .
")
        list(APPEND _list "<${namespace}#cc${_number}>")
    endforeach()
    string(REPLACE ";" ",\n        " _list "${_list}")
    foreach(_uri ${ARGN})
        string(APPEND _text "
<${_uri}>
    patch:readable
        ${_list} ;
    patch:writable
        ${_list} .
")
    endforeach()
    file(WRITE "${file}" "${_text}")
endfunction()

# The optional last argument is the plugin which replaces this one. lilv only
# looks for it in the manifest.
function(add_to_manifest uri files)
    set(_replaced_by "")
    if(ARGC GREATER 2)
        set(_replaced_by " ;\n    dct:isReplacedBy <${ARGV2}>")
    endif()
    string(APPEND SFIZZ2_MANIFEST "
<${uri}>
    a lv2:Plugin ;
    lv2:binary <Contents/Binary/sfizz${CMAKE_SHARED_MODULE_SUFFIX}> ;
    rdfs:seeAlso ${files}${_replaced_by} .
")
    set(SFIZZ2_MANIFEST "${SFIZZ2_MANIFEST}" PARENT_SCOPE)
endfunction()

file(GLOB _old_ttl "${SFIZZ2_BUNDLE_DIR}/*.ttl")
if(_old_ttl)
    file(REMOVE ${_old_ttl})
endif()
set(OUTPUT_GROUPS "")
set(SFIZZ2_PLUGINS "")
set(SFIZZ2_UI_PLUGINS "${SFIZZ2_URI}|out")
set(SFIZZ2_MANIFEST "@prefix atom: <http://lv2plug.in/ns/ext/atom#> .
@prefix dct:  <http://purl.org/dc/terms/> .
@prefix lv2:  <http://lv2plug.in/ns/lv2core#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
@prefix ui:   <http://lv2plug.in/ns/extensions/ui#> .
@prefix urid: <http://lv2plug.in/ns/ext/urid#> .
")
add_sfizz2_ttl("${SFIZZ2_URI}" "sfizz" "SFZ sampler" 1)
if(PLUGIN_LV2_MOD)
    # MOD devices show every parameter, and have no use for the others
    add_to_manifest("${SFIZZ2_URI}" "<sfizz-2.ttl>")
else()
    list(APPEND SFIZZ2_UI_PLUGINS "${SFIZZ2_URI}-multi|out" "${SFIZZ1_URI}|automate" "${SFIZZ1_URI}-multi|automate")
    add_sfizz2_ttl("${SFIZZ2_URI}-multi" "sfizz multi" "SFZ sampler with 8 stereo outputs" 8)
    configure_ttl(_sfizz1 sfizz-1.ttl.in)
    file(WRITE "${SFIZZ2_BUNDLE_DIR}/sfizz-1.ttl" "${_sfizz1}")
    # Sessions of sfizz 1 refer to its default files. The plugin doesn't need them,
    # but some hosts warn about the missing files of a session.
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/resources/DefaultInstrument.sfz"
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/DefaultScale.scl"
        DESTINATION "${SFIZZ2_BUNDLE_DIR}/Contents/Resources")
    # Hosts automate the first 128 controllers with MIDI events
    write_controllers_ttl("${SFIZZ2_BUNDLE_DIR}/sfizz-2-controllers.ttl"
        "${SFIZZ2_URI}" 128 "${SFIZZ2_URI}" "${SFIZZ2_URI}-multi")
    write_controllers_ttl("${SFIZZ2_BUNDLE_DIR}/sfizz-1-controllers.ttl"
        "${SFIZZ1_URI}" 128 "${SFIZZ1_URI}" "${SFIZZ1_URI}-multi")
    add_to_manifest("${SFIZZ2_URI}" "<sfizz-2.ttl>, <sfizz-2-controllers.ttl>")
    add_to_manifest("${SFIZZ2_URI}-multi" "<sfizz-2.ttl>, <sfizz-2-controllers.ttl>")
    add_to_manifest("${SFIZZ1_URI}" "<sfizz-1.ttl>, <sfizz-1-controllers.ttl>" "${SFIZZ2_URI}")
    add_to_manifest("${SFIZZ1_URI}-multi" "<sfizz-1.ttl>, <sfizz-1-controllers.ttl>" "${SFIZZ2_URI}-multi")
endif()
if(SFIZZ2_LV2_UI)
    if(WIN32)
        set(_ui_type WindowsUI)
    elseif(APPLE)
        set(_ui_type CocoaUI)
    else()
        set(_ui_type X11UI)
    endif()
    # The UI needs the events of the plugins, whose port has another name in sfizz 1
    set(_notifications "")
    foreach(_plugin ${SFIZZ2_UI_PLUGINS})
        string(REPLACE "|" ";" _plugin "${_plugin}")
        list(GET _plugin 0 _uri)
        list(GET _plugin 1 _symbol)
        string(APPEND _notifications " ;
    ui:portNotification [
        ui:plugin <${_uri}> ;
        lv2:symbol \"${_symbol}\" ;
        ui:protocol atom:eventTransfer
    ]")
    endforeach()
    string(APPEND SFIZZ2_MANIFEST "
<${SFIZZ2_URI}#ui>
    a ui:${_ui_type} ;
    ui:binary <Contents/Binary/sfizz_ui${CMAKE_SHARED_MODULE_SUFFIX}> ;
    lv2:requiredFeature urid:map, ui:parent, ui:idleInterface ;
    lv2:optionalFeature ui:touch, ui:resize ;
    lv2:extensionData ui:idleInterface, ui:resize${_notifications} .
")
endif()
configure_ttl(_sfizz2 sfizz-2.ttl.in)
file(WRITE "${SFIZZ2_BUNDLE_DIR}/sfizz-2.ttl" "${_sfizz2}")
file(WRITE "${SFIZZ2_BUNDLE_DIR}/manifest.ttl" "${SFIZZ2_MANIFEST}")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.md.in" "${SFIZZ2_BUNDLE_DIR}/LICENSE.md")

# --- Installation

if(NOT MSVC)
    install(DIRECTORY "${SFIZZ2_BUNDLE_DIR}" DESTINATION "${LV2_PLUGIN_INSTALL_DIR}"
        COMPONENT "lv2"
        USE_SOURCE_PERMISSIONS)
    bundle_dylibs(lv2
        "${LV2_PLUGIN_INSTALL_DIR}/sfizz.lv2/Contents/Binary/sfizz${CMAKE_SHARED_MODULE_SUFFIX}"
        COMPONENT "lv2")
    if(SFIZZ2_LV2_UI)
        bundle_dylibs(lv2-ui
            "${LV2_PLUGIN_INSTALL_DIR}/sfizz.lv2/Contents/Binary/sfizz_ui${CMAKE_SHARED_MODULE_SUFFIX}"
            COMPONENT "lv2")
    endif()
endif()
