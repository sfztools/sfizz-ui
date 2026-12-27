#!/bin/bash
# Publish the files as the release `nightly`, in place of those of the last night.
# The release stays the same one, so that the links to its files don't change and
# that nobody gets a notification each night.
#
# Usage: publish-nightly.sh <commit> <file>...
# GH_TOKEN and GH_REPO are those of the command line tool of GitHub.
set -euo pipefail

if [ $# -lt 2 ]; then
  echo "Usage: $0 <commit> <file>..." >&2
  exit 1
fi
commit="$1"
shift

notes="Automatic build of the development version, for testing: it may not work, and it
changes without notice. For anything else, use the [last release](https://github.com/$GH_REPO/releases/latest).

Built on $(date -u +%Y-%m-%d) from $commit.

- **Linux**: extract the archive, and see its \`INSTALL.txt\`. It needs glibc 2.28 or later.
  The one with \`arm64\` is for 64-bit ARM systems, such as those of the Raspberry Pi 4 and 5.
- **macOS**: the installer is not signed. After trying to open it, allow it in
  System Settings > Privacy & Security.
- **Windows**: the installer is not signed either, which SmartScreen may warn about.
  The zip has the same files, to put them where you want: see its \`INSTALL.txt\`."

if gh release view nightly > /dev/null 2>&1; then
  gh release upload nightly --clobber "$@"
  # Files which the build doesn't make anymore, or under another name
  gh release view nightly --json assets --jq '.assets[].name' | while read -r name; do
    for file in "$@"; do
      if [ "$(basename "$file")" = "$name" ]; then continue 2; fi
    done
    gh release delete-asset nightly "$name" --yes < /dev/null
  done
  gh release edit nightly --prerelease --title "Nightly build" --notes "$notes"
  # Last, so that the next night tries again if something fails before
  gh api -X PATCH "repos/$GH_REPO/git/refs/tags/nightly" -f sha="$commit" -F force=true --silent
else
  gh release create nightly --prerelease --latest=false --target "$commit" \
    --title "Nightly build" --notes "$notes" "$@"
fi
