#!/bin/bash
# Load test of the scheduler (DECISIONS.md K-124): every program of tests/stress runs RUNS times with
# each worker count, each run under a time limit. One hang, crash, leak or wrong output is a failure.
#   usage: scripts/thread_stress.sh <saqut> [runs] [workers] [program...]
#   scripts/thread_stress.sh build-release/saqut 50 "1 2 4 8"
SQ=$(realpath "$1")
RUNS=${2:-50}
WORKERS=${3:-"1 2 4 8"}
shift $(($# < 3 ? $# : 3))
ROOT=$(cd "$(dirname "$0")/.." && pwd)
LIMIT=${STRESS_TIMEOUT:-120}
programs=("$@")
[ ${#programs[@]} = 0 ] && programs=($(cd "$ROOT/tests/stress" && ls *.sqt | sed 's/\.sqt$//'))
total=0
failed=0
echo "| program | workers | runs | failures | seconds |"
echo "|---|---|---|---|---|"
for name in "${programs[@]}"; do
    source="$ROOT/tests/stress/$name.sqt"
    wanted=$(sed -n 's|^// OUTPUT: ||p' "$source")
    panic=$(sed -n 's|^// PANIC: ||p' "$source")
    code=0
    [ -n "$panic" ] && code=101
    for w in $WORKERS; do
        bad=0
        start=$SECONDS
        for ((i = 0; i < RUNS; i++)); do
            errors=$(mktemp)
            got=$(SAQUT_WORKERS=$w timeout "$LIMIT" "$SQ" "$source" 2>"$errors")
            status=$?
            if [ "$status" != "$code" ] || [ "$got" != "$wanted" ] ||
                { [ -n "$panic" ] && ! grep -qF "$panic" "$errors"; }; then
                bad=$((bad + 1))
                if [ "$bad" = 1 ]; then
                    echo "FAIL $name workers=$w run=$i exit=$status" >&2
                    echo "$got" | head -10 >&2
                    head -30 "$errors" >&2
                fi
            fi
            rm -f "$errors"
        done
        total=$((total + RUNS))
        failed=$((failed + bad))
        echo "| $name | $w | $RUNS | $bad | $((SECONDS - start)) |"
    done
done
echo "stress: $total runs, $failed failed"
[ "$failed" = 0 ]
