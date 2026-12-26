#!/usr/bin/env bash
# The tests of the terminal screen (tools/tui): the pure parts in saQut, then the screen itself in a
# pseudo terminal. `tests/tui.sh [compiler]`; with `BUILT=1` the screen is first compiled with
# `saqut build` and the screen tests use that program.
here=$(dirname "$(readlink -f "$0")")
SAQUT=${1:-${SAQUT:-$(command -v saqut)}}
export SAQUT=$(readlink -f "$SAQUT")
[ -x "$SAQUT" ] || { echo "no saqut: set SAQUT"; exit 2; }
failed=0
"$SAQUT" check "$here/../tools/tui/main.sqt" || failed=1
"$SAQUT" check "$here/../tools/tui/screen.sqt" || failed=1
"$SAQUT" check "$here/../tools/tui/snapshot.sqt" || failed=1
for unit in "$here"/tui/unit_*.sqt; do
    timeout 60 "$SAQUT" run "$unit" -O0 || failed=1
done
if [ -n "$BUILT" ]; then
    folder=$(mktemp -d) || exit 2
    trap 'rm -rf "$folder"' EXIT
    "$SAQUT" build "$here/../tools/tui/screen.sqt" -o "$folder/screen" || exit 1
    export SAQUT_TUI_BINARY="$folder/screen"
fi
for suite in screen commands menu lab race bench result question; do
    PYTHONDONTWRITEBYTECODE=1 python3 "$here/tui/test_$suite.py" || failed=1
done
exit $failed
