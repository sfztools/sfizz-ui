#!/bin/bash
# Check that the plugins and the application only need libraries which come with
# the system, so that they run without installing anything else.
#
# Usage: check-dependencies.sh <file or bundle>...
# On Linux, set MAX_GLIBC to also check the version of glibc which they need.
set -e

if [ $# -eq 0 ]; then
  echo "Usage: $0 <file or bundle>..." >&2
  exit 1
fi

# The libraries which are allowed, as an extended regular expression
case "$(uname -s)" in
  Darwin)
    allowed='/System/Library/.*|/usr/lib/.*'
    ;;
  Linux)
    # Desktops have the ones of X11 and Fontconfig. The others, such as Vulkan and
    # ALSA, are loaded at run time.
    allowed='ld-linux.*|lib(c|m|dl|rt|pthread)\.so\.[0-9]+'
    allowed+='|libX11\.so\.6|libXrandr\.so\.2|libxcb\.so\.1|libxcb-present\.so\.0|libfontconfig\.so\.1'
    ;;
  *)
    # Those of Windows 10, and the one of Pure Data for its external. The runtime
    # of Visual C++ (vcruntime140.dll, msvcp140.dll) is not a part of Windows.
    allowed='(advapi32|bcrypt|comctl32|comdlg32|d2d1|d3d11|d3dcompiler_47|dwmapi|dwrite|dxgi'
    allowed+='|gdi32|imm32|kernel32|ole32|oleaut32|pd|setupapi|shcore|shell32|shlwapi|user32'
    allowed+='|uuid|uxtheme|version|windowscodecs|winmm|ws2_32'
    allowed+='|api-ms-win-core-[a-z0-9-]+)\.dll'
    ;;
esac

libraries() { # <binary>
  case "$(uname -s)" in
    # The first line of each architecture is the name of the file
    Darwin) otool -L "$1" | sed -n 's/^[[:space:]]\{1,\}\(.*\) (compatibility.*/\1/p' ;;
    Linux) readelf -d "$1" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' ;;
    *) dumpbin -nologo -dependents "$1" | tr -d '\r' | sed -n 's/^ \{1,\}\([^ ]*\.dll\)$/\1/Ip' ;;
  esac | sort -u
}

is_binary() { # <file>
  case "$(uname -s)" in
    Darwin) file -b "$1" | grep -q "Mach-O" ;;
    Linux) readelf -h "$1" > /dev/null 2>&1 ;;
    *) [ "$(head -c 2 "$1" | tr -d '\0')" = "MZ" ] ;;
  esac
}

failed=0
for path in "$@"; do
  count=0
  while IFS= read -r binary; do
    is_binary "$binary" || continue
    count=$((count + 1))
    needed="$(libraries "$binary")"
    echo "$binary:" $needed
    # Each of them needs at least the C library, or else the tool failed
    if [ -z "$needed" ]; then
      echo "  Could not read its dependencies" >&2
      failed=1
    fi
    unexpected="$(echo "$needed" | grep -vixE "$allowed" || true)"
    if [ -n "$unexpected" ]; then
      echo "  Unexpected:" $unexpected >&2
      failed=1
    fi
    if [ -n "$MAX_GLIBC" ]; then
      glibc="$(objdump -T "$binary" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -uV | tail -n 1)"
      echo "  glibc $glibc"
      if [ "$(printf '%s\n' "$glibc" "$MAX_GLIBC" | sort -V | tail -n 1)" != "$MAX_GLIBC" ]; then
        echo "  Needs a version of glibc after $MAX_GLIBC" >&2
        failed=1
      fi
    fi
  done < <(find "$path" -type f)
  if [ $count -eq 0 ]; then
    echo "$path: no binary found" >&2
    failed=1
  fi
done
exit $failed
