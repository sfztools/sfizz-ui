#!/bin/bash
# Check that the standalone application opens its window and handles its events,
# which is when it saves the session.

set -e

app="$1"
if [ ! -x "$app" ]; then
  echo "Usage: $0 <executable>" >&2
  exit 1
fi

case "$(uname -s)" in
  Darwin) session="$HOME/Library/Application Support/SFZTools/sfizz/standalone.session" ;;
  Linux) session="${XDG_CONFIG_HOME:-$HOME/.config}/SFZTools/sfizz/standalone.session" ;;
  *) session="$(cygpath "$APPDATA")/SFZTools/sfizz/standalone.session" ;;
esac
if [ -e "$session" ]; then
  echo "There is a session already, which this would replace: $session" >&2
  exit 1
fi

echo "<region> sample=*sine" > check-standalone.sfz
"$app" check-standalone.sfz &
pid=$!
trap 'kill $pid 2> /dev/null || true; rm -f check-standalone.sfz' EXIT

for _ in $(seq 30); do
  sleep 1
  if ! kill -0 $pid 2> /dev/null; then
    echo "The application quit" >&2
    exit 1
  fi
  if grep -q check-standalone.sfz "$session" 2> /dev/null; then
    sleep 3 # drawing the window
    kill -0 $pid
    rm "$session"
    echo "The application works"
    exit 0
  fi
done
echo "The application did not save its session" >&2
exit 1
