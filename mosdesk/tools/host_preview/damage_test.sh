#!/bin/sh
# Builds and runs damage_test.c: the real mosWM compositor on the host, with
# every partially repainted frame compared against a full repaint.
# Needs: gcc. No SDK, no Minimal-OS.
#   ./mosdesk/tools/host_preview/damage_test.sh [steps]
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=$(CDPATH= cd -- "$HERE/../../.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
CF="-std=gnu17 -O1 -Wall -Wno-unused-function -iquote $HERE/stubs -I$ROOT -I$ROOT/mosdesk/libraries/ttrend/include"
for f in damage_test sdk_impl pwhash_stub; do gcc $CF -c "$HERE/$f.c" -o "$WORK/$f.o"; done
gcc "$WORK"/*.o -o "$WORK/damage_test"
for fonts in 1 0; do
  S="$WORK/run$fonts"
  mkdir -p "$S/0:/programs/mosWM/assets/fonts" \
    "$S/0:/programs/mosWM/assets/cursors/Posy"
  cp "$ROOT/mosWM/assets/cursors/Posy/arrow.cur" \
    "$S/0:/programs/mosWM/assets/cursors/Posy/"
done
cp "$ROOT"/mosdesk/fonts/*.otf "$WORK/run1/0:/programs/mosWM/assets/fonts/"
# Each in its own process, four at a time.
STEPS=${1:-600}
run() { # name, folder, settings, further arguments
  if (cd "$WORK/$2" && env $3 "$WORK/damage_test" "$STEPS" $4) \
    >"$WORK/$1.log" 2>&1; then result=ok; else result=FAILED; fi
  echo "== $1: $result"; cat "$WORK/$1.log"
  [ "$result" = ok ] || touch "$WORK/failed"
}
run plain run1 A=1 "" & run bitmap-font run0 A=1 "" &
run no-layer run1 A=1 "/dev/null nolayer" & run many-aero run1 "STYLE=1 MANY=1" "" &
wait
run scale-200 run1 SCALE=2 "" & run three-screens run1 SCREENS=1 "" &
wait
[ ! -e "$WORK/failed" ]
