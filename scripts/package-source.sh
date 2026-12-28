#!/bin/bash
# Make the archive of the source code, with the dependencies in "external", so that
# it builds without a network. cmake/SfizzPluginsDeps.cmake finds them there.
#
# It has the last commit, without the changes which are not committed. This needs
# Linux, with the packages which BUILDING.md lists.

set -euo pipefail

if [ $# -ne 1 ]; then
  echo "Usage: $0 <archive.tar.gz>" >&2
  exit 1
fi
archive="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
source_dir="$(cd "$(dirname "$0")/.." && pwd)"

work_dir="$(mktemp -d)"
trap 'rm -rf "$work_dir"' EXIT

name="$(basename "$archive" .tar.gz)"
folder="$work_dir/$name"
external="$folder/external"
git -C "$source_dir" archive --prefix="$name/" HEAD | tar -C "$work_dir" -xf -

# In a cache of its own, since the one of the user may have other versions
cmake -S "$folder" -B "$work_dir/build" \
  -DCPM_SOURCE_CACHE="$external/cpm-cache" -DSFIZZ_PLUGINS_DOWNLOAD_DEPENDENCIES_ONLY=ON

# Those that Visage downloads, which don't go through CPM
mkdir "$external/fetchcontent"
for dependency in freetype glslang spirv_cross vulkan_headers; do
  if [ ! -d "$work_dir/build/_deps/$dependency-src" ]; then
    # Visage doesn't download the headers of Vulkan if the system has them
    echo "$dependency was not downloaded, is it installed on this system?" >&2
    exit 1
  fi
  mv "$work_dir/build/_deps/$dependency-src" "$external/fetchcontent/$dependency"
done

# What takes the most space and is not needed. Each one has to exist, so that this
# list follows the dependencies.
unused=(
  cpm-cache/clap/*/artwork
  cpm-cache/libremidi/*/tests
  cpm-cache/sfizz/*/benchmarks
  cpm-cache/sfizz/*/tests
  cpm-cache/simde/*/test
  cpm-cache/vst3sdk/*/public.sdk/samples
  fetchcontent/glslang/Test
  fetchcontent/spirv_cross/reference
)
for pattern in "${unused[@]}"; do
  for path in "$external"/$pattern; do
    if [ ! -d "$path" ]; then
      echo "$pattern doesn't exist anymore, update the list of $0" >&2
      exit 1
    fi
    rm -r "$path"
  done
done
find "$external" -name .git -prune -exec rm -rf {} +
find "$external/cpm-cache" -maxdepth 2 -name '*.lock' -delete

# The same contents give the same archive
tar -C "$work_dir" --sort=name --owner=0 --group=0 --numeric-owner \
  --mtime="@$(git -C "$source_dir" log -1 --format=%ct)" -cf - "$name" | gzip -9n > "$archive"
