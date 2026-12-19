#!/bin/sh
set -eu

BUILD_DIR="${1:-build/linux}"

if [ ! -f "${BUILD_DIR}/compile_commands.json" ]; then
    cmake --preset linux -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
fi

clang-tidy -p "${BUILD_DIR}" \
    --warnings-as-errors='' \
    --header-filter='.*plugins/.*' \
    plugins/vst/SfizzVstController.cpp \
    plugins/vst/SfizzVstProcessor.cpp \
    plugins/vst/SfizzVstEditor.cpp \
    plugins/vst/SfizzVstState.cpp \
    plugins/lv2/sfizz.cpp \
    plugins/lv2/sfizz_ui.cpp \
    plugins/editor/src/editor/Editor.cpp \
    plugins/editor/src/editor/GUIComponents.cpp \
    plugins/editor/src/editor/GUIDefs.cpp \
    plugins/editor/src/editor/GUIHelpers.cpp \
    plugins/editor/src/editor/GUIPiano.cpp \
    plugins/common/plugin/InstrumentDescription.cpp \
    plugins/common/plugin/MessageUtils.cpp \
    plugins/common/plugin/NativeHelpers.cpp \
    plugins/common/plugin/SfizzFileScan.cpp \
    plugins/common/plugin/SfizzSettings.cpp
