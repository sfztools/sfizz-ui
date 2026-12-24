#!/bin/sh
# Check all the sources of the plugins which a build directory compiles
set -eu

BUILD_DIR="${1:-build/linux}"

if [ ! -f "${BUILD_DIR}/compile_commands.json" ]; then
    echo "Usage: $0 [build directory], after its CMake configuration" >&2
    exit 1
fi

run-clang-tidy -quiet -p "${BUILD_DIR}" "$(cd "$(dirname "$0")/.." && pwd)/plugins/.*"
