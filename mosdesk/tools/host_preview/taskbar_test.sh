#!/bin/sh
# Builds and runs taskbar_test.c and screens_test.c. Needs: gcc. No SDK, no Minimal-OS.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../../.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
for t in taskbar_test screens_test; do
  gcc -std=gnu17 -Wall -Wextra -iquote "$HERE/stubs" -I"$ROOT" "$HERE/$t.c" -o "$WORK/$t"
  "$WORK/$t"
done
