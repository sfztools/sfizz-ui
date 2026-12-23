#!/bin/bash
# Adapted from Distrho's package-osx-bundles.sh script

set -e

build_dir="${1:-build}"

if [ -d "$build_dir" ]; then
  cd "$build_dir"
else
  echo "Build directory not found: $build_dir" >&2
  echo "Usage: $0 [build directory]" >&2
  exit 1
fi

rm -rf app
rm -rf au
rm -rf clap
rm -rf lv2
rm -rf vst3

mkdir app au clap lv2 vst3
mv sfizz.app app/
mv sfizz.component au/
mv sfizz.clap clap/
mv sfizz.lv2 lv2/
mv sfizz.vst3 vst3/

# Otherwise the installer replaces a copy which is elsewhere, such as in a build directory
pkgbuild --analyze --root "${PWD}/app/" app.plist
plutil -replace 0.BundleIsRelocatable -bool NO app.plist

pkgbuild \
  --identifier "sfz.tools.sfizz.app.bundle" \
  --install-location "/Applications/" \
  --root "${PWD}/app/" \
  --component-plist app.plist \
  sfz-tools-sfizz-app-bundle.pkg

pkgbuild \
  --identifier "sfz.tools.sfizz.au.bundle" \
  --install-location "/Library/Audio/Plug-Ins/Components/" \
  --root "${PWD}/au/" \
  sfz-tools-sfizz-au-bundle.pkg

pkgbuild \
  --identifier "sfz.tools.sfizz.clap.bundle" \
  --install-location "/Library/Audio/Plug-Ins/CLAP/" \
  --root "${PWD}/clap/" \
  sfz-tools-sfizz-clap-bundle.pkg

pkgbuild \
  --identifier "sfz.tools.sfizz.lv2.bundle" \
  --install-location "/Library/Audio/Plug-Ins/LV2/" \
  --root "${PWD}/lv2/" \
  sfz-tools-sfizz-lv2-bundle.pkg

pkgbuild \
  --identifier "sfz.tools.sfizz.vst3.bundle" \
  --install-location "/Library/Audio/Plug-Ins/VST3/" \
  --root "${PWD}/vst3/" \
  sfz-tools-sfizz-vst3-bundle.pkg
