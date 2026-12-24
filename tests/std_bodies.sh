#!/usr/bin/env bash
# `run`, `build` and `check` look only at the std bodies a program reaches (check/CheckStandard.cpp),
# so a mistake in another one would not show. Here every module is imported and every body of the
# standard library is parsed and checked. Usage: tests/std_bodies.sh <saqut>
SAQUT=$(readlink -f "$1")
STD="$(cd "$(dirname "$0")/.." && pwd)/std"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
number=0
for file in "$STD"/*.sqt; do
    module=$(basename "$file" .sqt)
    # the first exported name that is no member (those are not imported)
    name=$(LC_ALL=C sed -nE 's/^export +(struct|class|const) +([A-Za-z0-9_]+).*/\2/p;
        /^export +(struct|class|const) /d;
        /\((self|type) :/d;
        s/^export [^(]*[ ]([A-Za-z0-9_]+)(<[^(]*>)?\(.*/\1/p' "$file" | grep -v '^__' | head -1)
    [ -n "$name" ] || continue # only members: `string` and `array` are in every program
    number=$((number + 1))
    echo "import { $name as imported$number } from \"$module\";"
done >"$WORK/all.sqt"
printf 'int main() {\n    return 0;\n}\n' >>"$WORK/all.sqt"
echo "$number modules imported"
[ "$number" -gt 20 ] || exit 1
SAQUT_CHECK_ALL_STD=1 "$SAQUT" check "$WORK/all.sqt"
