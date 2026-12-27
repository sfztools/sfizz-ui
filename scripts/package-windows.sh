#!/bin/bash
# Make the archive for Windows from the plugins and the application of a build directory

set -euo pipefail

if [ $# -ne 2 ] || [ ! -f "$1/CMakeCache.txt" ]; then
  echo "Usage: $0 <build directory> <archive.zip>" >&2
  exit 1
fi
build_dir="$1"
archive="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
source_dir="$(dirname "$0")/.."

work_dir="$(mktemp -d)"
trap 'rm -rf "$work_dir"' EXIT

name="$(basename "$archive" .zip)"
folder="$work_dir/$name"
mkdir "$folder"
cp -r "$build_dir"/sfizz.{exe,clap,lv2,vst3} "$build_dir/pd" "$folder"
# What the linker leaves next to the plugins
find "$folder" -type f \( -name '*.exp' -o -name '*.ilk' -o -name '*.lib' -o -name '*.pdb' \) -delete

# With the line endings of Windows, for the Notepad
sed 's/\r*$/\r/' "$source_dir/LICENSE" > "$folder/LICENSE.txt"
sed 's/$/\r/' > "$folder/INSTALL.txt" << 'END'
Copy the plugins that you need to a folder which your host looks into. These ones
don't need the rights of an administrator, and you may have to create them:

  sfizz.clap    %LOCALAPPDATA%\Programs\Common\CLAP
  sfizz.lv2     %APPDATA%\LV2
  sfizz.vst3    %LOCALAPPDATA%\Programs\Common\VST3

Remove the previous version of sfizz first, or uninstall it if it came with the
installer. "sfizz.lv2" and "sfizz.vst3" are folders, to copy whole.

"pd" has the external for Pure Data.

"sfizz.exe" is the standalone application, which runs from any folder.
END

rm -f "$archive"
(cd "$work_dir" && cmake -E tar cf "$archive" --format=zip "$name")
