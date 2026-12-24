#!/bin/bash
# Make the macOS installer from the plugins of a build directory
# Adapted from Distrho's package-osx-bundles.sh script

set -e

if [ $# -ne 2 ] || [ ! -f "$1/CMakeCache.txt" ]; then
  echo "Usage: $0 <build directory> <installer.pkg>" >&2
  exit 1
fi
build_dir="$1"
installer="$2"
resources="$(dirname "$0")/plugin.pkg"
version="$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$build_dir/CMakeCache.txt")"

work_dir="$(mktemp -d)"
trap 'rm -rf "$work_dir"' EXIT

package() { # <format> <bundle> <folder in Plug-Ins>
  mkdir "$work_dir/$1"
  ditto "$build_dir/$2" "$work_dir/$1/$2"
  pkgbuild \
    --identifier "sfz.tools.sfizz.$1.bundle" \
    --version "$version" \
    --install-location "/Library/Audio/Plug-Ins/$3/" \
    --root "$work_dir/$1/" \
    "$work_dir/sfz-tools-sfizz-$1-bundle.pkg"
}
package au sfizz.component Components
package clap sfizz.clap CLAP
package lv2 sfizz.lv2 LV2
package vst3 sfizz.vst3 VST3

mkdir "$work_dir/app"
ditto "$build_dir/sfizz.app" "$work_dir/app/sfizz.app"
# Otherwise the installer replaces a copy which is elsewhere, such as in a build directory
pkgbuild --analyze --root "$work_dir/app/" "$work_dir/app.plist"
plutil -replace 0.BundleIsRelocatable -bool NO "$work_dir/app.plist"
pkgbuild \
  --identifier "sfz.tools.sfizz.app.bundle" \
  --version "$version" \
  --install-location "/Applications/" \
  --root "$work_dir/app/" \
  --component-plist "$work_dir/app.plist" \
  "$work_dir/sfz-tools-sfizz-app-bundle.pkg"

productbuild \
  --distribution "$resources/package.xml" \
  --resources "$resources" \
  --package-path "$work_dir" \
  --identifier "sfz.tools.sfizz" \
  --version "$version" \
  "$installer"
