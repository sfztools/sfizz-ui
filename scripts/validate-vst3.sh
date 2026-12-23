#!/bin/bash
# Run pluginval on a VST3, and make sure that it could open the UI of each of its
# plug-ins: pluginval succeeds when a plug-in says that it has no UI.
#
# Usage: validate-vst3.sh <pluginval> <VST3> <number of plug-ins>
set -e

log=$(mktemp)
if ! "$1" --validate-in-process --verbose --strictness-level 8 --validate "$2" > "$log" 2>&1; then
  cat "$log"
  exit 1
fi
grep "^Starting tests\|^Time taken to open\|^SUCCESS" "$log"

opened=$(grep -c "Time taken to open editor (warm)" "$log" || true)
if [ "$opened" -ne "$3" ]; then
  echo "The UI opened in $opened of the $3 plug-ins"
  exit 1
fi
echo "The UI opened in all the plug-ins"
