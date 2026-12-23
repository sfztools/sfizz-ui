#!/bin/sh
set -eu

BUILD_DIR="${1:-build/linux}"

if [ ! -f "${BUILD_DIR}/compile_commands.json" ]; then
    cmake --preset linux -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
fi

clang-tidy -p "${BUILD_DIR}" \
    --warnings-as-errors='' \
    --header-filter='.*plugins/.*' \
    plugins/sfizz2/core/Core.cpp \
    plugins/sfizz2/clap/ClapPlugin.cpp \
    plugins/sfizz2/clap/Parameters.cpp \
    plugins/sfizz2/clap/PresetDiscovery.cpp \
    plugins/sfizz2/clap/Session.cpp \
    plugins/sfizz2/lv2/Lv2Plugin.cpp \
    plugins/sfizz2/lv2/Lv2Ui.cpp \
    plugins/sfizz2/ui/ControlsPanel.cpp \
    plugins/sfizz2/ui/Editor.cpp \
    plugins/sfizz2/ui/SettingsPanel.cpp \
    plugins/sfizz2/ui/TitleBar.cpp \
    plugins/sfizz2/ui/Widgets.cpp \
    plugins/common/plugin/InstrumentDescription.cpp \
    plugins/common/plugin/MessageUtils.cpp \
    plugins/common/plugin/NativeHelpers.cpp \
    plugins/common/plugin/SfizzFileScan.cpp \
    plugins/common/plugin/SfizzSettings.cpp
