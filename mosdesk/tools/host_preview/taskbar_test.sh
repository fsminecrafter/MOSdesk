#!/bin/sh
# Builds and runs taskbar_test.c. Needs: gcc. No SDK, no Minimal-OS.
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../../.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
gcc -std=gnu17 -Wall -Wextra -I"$ROOT" "$HERE/taskbar_test.c" -o "$WORK/taskbar_test"
"$WORK/taskbar_test"
