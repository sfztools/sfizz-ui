#!/bin/bash
# Make the archive for Linux from the plugins and the application of a build directory

set -e

if [ $# -ne 2 ] || [ ! -f "$1/CMakeCache.txt" ]; then
  echo "Usage: $0 <build directory> <archive.tar.gz>" >&2
  exit 1
fi
build_dir="$1"
archive="$2"
source_dir="$(dirname "$0")/.."

work_dir="$(mktemp -d)"
trap 'rm -rf "$work_dir"' EXIT

folder="$work_dir/$(basename "$archive" .tar.gz)"
mkdir "$folder"
cp -r "$build_dir"/sfizz{,.clap,.lv2,.vst3} "$source_dir/LICENSE" "$folder"
cat > "$folder/INSTALL.txt" << END
Copy the plugins that you need to these folders, which you may have to create:

  sfizz.clap    ~/.clap
  sfizz.lv2     ~/.lv2
  sfizz.vst3    ~/.vst3

Remove the previous version of sfizz.lv2 and sfizz.vst3 first.

"sfizz" is the standalone application, which runs from any folder.

The user interface needs a Vulkan driver.
END
tar -C "$work_dir" --owner=0 --group=0 -czf "$archive" "$(basename "$folder")"
