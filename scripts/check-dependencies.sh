#!/bin/bash
# Check that the plugins and the application only need libraries which come with
# the system, so that they run without installing anything else.
#
# Usage: check-dependencies.sh <file or bundle>...
# Set MAX_SYSTEM to also check the oldest system which they run on: a version of
# glibc on Linux, or of macOS for the x86_64 part of universal binaries.
set -euo pipefail

if [ $# -eq 0 ]; then
  echo "Usage: $0 <file or bundle>..." >&2
  exit 1
fi

# For each system:
#   allowed      The libraries, as an extended regular expression
#   is_binary    Whether a file is a plugin or a program
#   libraries    The libraries which a binary needs
#   system       The version of the system which a binary needs
case "$(uname -s)" in
  Darwin)
    allowed='/System/Library/.*|/usr/lib/.*'
    is_binary() { file -b "$1" | grep -q "Mach-O"; }
    # The other lines are the name of the file, for each architecture
    libraries() { otool -L "$1" | sed -n 's/^[[:space:]]\{1,\}\(.*\) (compatibility.*/\1/p'; }
    # There is no macOS before 11 on arm64, so its version says nothing
    system() {
      lipo "$1" -verify_arch arm64 x86_64 &&
        vtool -arch x86_64 -show-build "$1" | awk '!v && ($1 == "minos" || $1 == "version") { v = $2 } END { print v }'
    }
    ;;
  Linux)
    # Desktops have the ones of X11 and Fontconfig. The others, such as Vulkan and
    # ALSA, are loaded at run time.
    allowed='ld-linux.*|lib(c|m|dl|rt|pthread)\.so\.[0-9]+'
    allowed+='|libX11\.so\.6|libXrandr\.so\.2|libxcb\.so\.1|libxcb-present\.so\.0|libfontconfig\.so\.1'
    is_binary() { readelf -h "$1" > /dev/null 2>&1; }
    libraries() { readelf -d "$1" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p'; }
    system() { readelf -V "$1" | sed -n 's/.*Name: GLIBC_\([0-9.]*\) .*/\1/p' | sort -V | tail -n 1; }
    ;;
  *)
    # Those of Windows 10, and the one of Pure Data for its external. The runtime
    # of Visual C++ (vcruntime140.dll, msvcp140.dll) is not a part of Windows.
    allowed='(advapi32|bcrypt|comctl32|comdlg32|d2d1|d3d11|d3dcompiler_47|dwmapi|dwrite|dxgi'
    allowed+='|gdi32|imm32|kernel32|ole32|oleaut32|pd|setupapi|shcore|shell32|shlwapi|user32'
    allowed+='|uuid|uxtheme|version|windowscodecs|winmm|ws2_32'
    allowed+='|api-ms-win-core-[a-z0-9-]+)\.dll'
    is_binary() { file -b "$1" | grep -q "^PE32"; }
    libraries() {
      dumpbin -nologo -dependents "$1" | tr -d '\r' | tr '[:upper:]' '[:lower:]' |
        sed -n 's/^ \{1,\}\([^ ]*\.dll\)$/\1/p'
    }
    system() { echo "MAX_SYSTEM is not supported on Windows" >&2; }
    ;;
esac

failed=0
fail() {
  echo "  $1" >&2
  failed=1
}

for path in "$@"; do
  count=0
  while IFS= read -r binary; do
    is_binary "$binary" || continue
    count=$((count + 1))
    needed="$(libraries "$binary" | sort -u)" || needed=""
    echo "$binary: ${needed//$'\n'/ }"
    # Each of them needs at least the C library, or else the tool failed
    if [ -z "$needed" ]; then
      fail "Could not read its dependencies"
    fi
    unexpected="$(grep -vxE "$allowed" <<< "$needed" || true)"
    if [ -n "$unexpected" ]; then
      fail "Unexpected: ${unexpected//$'\n'/ }"
    fi
    if [ -n "${MAX_SYSTEM:-}" ]; then
      version="$(system "$binary")" || version=""
      echo "  Needs the system ${version:-(unknown)}"
      if [ -z "$version" ]; then
        fail "Could not read the version of the system"
      elif [ "$(printf '%s\n' "$version" "$MAX_SYSTEM" | sort -V | tail -n 1)" != "$MAX_SYSTEM" ]; then
        fail "This is after $MAX_SYSTEM"
      fi
    fi
  done < <(find "$path" -type f)
  if [ $count -eq 0 ]; then
    echo "$path:"
    fail "No binary found"
  fi
done
exit $failed
