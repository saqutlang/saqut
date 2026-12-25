#!/usr/bin/env bash
# T-0 experiment tests (build with -DSAQUT_EXPERIMENT=ON): usage: scripts/experiment_tests.sh <saqut-binary>
#  1. --rc-count gives the hand-counted values in tests/experiment/*.sqt (`// EXPECT_COUNT:` line)
#  2. every tests/sqt program with `// OUTPUT:` lines (and no ERROR/PANIC) prints the same under --norc
saqut=${1:?usage: experiment_tests.sh <saqut-binary>}
root=$(cd "$(dirname "$0")/.." && pwd)
saqut=$(realpath "$saqut")
# the programs write files by relative names: each one runs in an empty directory of its own
work=$(mktemp -d)
trap 'chmod -R u+rwx "$work"; rm -rf "$work"' EXIT
fail=0; total=0
for f in "$root"/tests/experiment/*.sqt; do
    want=$(sed -n 's|^// EXPECT_COUNT: \([^—]*\).*|\1|p' "$f" | sed 's/ *$//')
    got=$(cd "$work" && "$saqut" "$f" --rc-count 2>&1 >/dev/null | sed -n 's|^\[rc-count\] \(allocations=[0-9]* retains=[0-9]* releases=[0-9]* bytes_allocated=[0-9]*\).*|\1|p')
    total=$((total+1))
    if [ "$want" != "$got" ]; then echo "FAIL count $(basename "$f"): want [$want] got [$got]"; fail=$((fail+1)); fi
done
for f in "$root"/tests/sqt/*.sqt; do
    [ "$(basename "$f")" = std_primitive_probe.sqt ] && continue # needs the test driver's probe module
    grep -qE '^// (ERROR|PANIC|PANIC_AT|STACK_KB)' "$f" && continue
    grep -q '^// OUTPUT:' "$f" || continue
    want=$(sed -n 's|^// OUTPUT: \?\(.*\)$|\1|p' "$f")
    directory=$work/$(basename "$f" .sqt)
    mkdir "$directory"
    got=$(cd "$directory" && "$saqut" "$f" ${EXPERIMENT_FLAGS:---norc=268435456} 2>/dev/null)
    code=$?
    total=$((total+1))
    # --alloc=fast keeps the leak counter: exit 3 (LEAK) is a failure unless the program expects one
    if [ "${EXPERIMENT_FLAGS:-}" = "--alloc=fast" ] && [ "$code" = 3 ] && ! grep -q '^// LEAK_EXPECTED' "$f"; then
        echo "FAIL leak $(basename "$f")"; fail=$((fail+1))
    fi
    if [ "$want" != "$got" ]; then echo "FAIL mode $(basename "$f")"; fail=$((fail+1)); fi
done
echo "experiment tests: $total checks, $fail failed"
[ "$fail" = 0 ]
