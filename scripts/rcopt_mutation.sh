#!/bin/bash
# rc-opt mutation sweep: SAQUT_RCOPT_MUTATE=N deliberately injects a bug into the pass (src/heavyir/RcOpt.cpp).
# The tests/rcopt unit tests and the tests/hir equivalence tests (saqut hirtest) must catch it.
# The binary must be built with -DSAQUT_MUTATION_TESTS=ON (the normal binary has no switch).
#   usage: scripts/rcopt_mutation.sh [saqut-path]   (default build-mutation/saqut)
#  0 control (no mutation, 0 failures expected) | 1 delete even with a call | 2 delete even with field_set/array_set/array_push
#  3 delete even with another release | 4 delete even if it writes to a $variable | 5 do not check that the release is of the same value
# Exit code: 1 if the control is not clean or one of 1..5 is not caught.
SQ=${1:-build-mutation/saqut}
status=0
for n in 0 1 2 3 4 5; do
  out=$(SAQUT_RCOPT_MUTATE=$n "$SQ" hirtest 2>&1)
  fails=$(echo "$out" | grep -c 'FAIL')
  echo "RCOPT-MUT $n: $fails failed | $(echo "$out" | grep 'hir tests' | cut -c1-50)"
  echo "$out" | grep -A1 'FAIL' | grep -v '^--' | paste - - | sed 's/\[FAIL\] //; s/  */ /g' | cut -c1-200 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n was NOT CAUGHT"; status=1; fi
done
exit $status
