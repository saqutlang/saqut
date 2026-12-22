#!/bin/bash
# rc-opt mutation sweep: SAQUT_RCOPT_MUTATE=N deliberately injects a bug into the pass (src/heavyir/RcOpt.cpp).
# The tests/rcopt unit tests and the tests/hir equivalence tests (saqut-tests hir) must catch it.
# The binary must be built with -DSAQUT_MUTATION_TESTS=ON (the normal binary has no switch).
#   usage: scripts/rcopt_mutation.sh [saqut-path]   (default build-mutation/saqut)
#  0 control (no mutation, 0 failures expected) | 1 delete even with a call | 2 delete even with field_set/array_set/array_push
#  3 delete even with another release | 4 delete even if it writes to a $variable | 5 do not check that the release is of the same value
# Rule C (src/heavyir/RcOptMove.cpp): 6 the interval may read or write V | 7 the interval is not checked at all (call, pop, release)
#  8 V may be read after the release | 9 the retained value may have more than one moving use
# 10 rule C also moves pairs of types that may cycle when the moving use is a heap write (field_set, array_push, array_set ...; the cycle is never registered; caught by saqut-tests sqt cycles_ctor_*)
# Exit code: 1 if the control is not clean or one of 1..10 is not caught.
SQ=${1:-build-mutation/saqut}
TESTS="$(dirname "$SQ")/saqut-tests"
if [ ! -x "$TESTS" ]; then echo "ERROR: no $TESTS (build the saqut-tests target)"; exit 1; fi
status=0
for n in 0 1 2 3 4 5 6 7 8 9 10; do
  suite=hir
  [ "$n" = 10 ] && suite=sqt # a leaked cycle is only seen by the sqt leak check
  out=$(SAQUT_RCOPT_MUTATE=$n "$TESTS" $suite 2>&1)
  fails=$(echo "$out" | grep -c 'FAIL')
  echo "RCOPT-MUT $n: $fails failed | $(echo "$out" | grep -E '(hir|sqt) tests' | cut -c1-50)"
  echo "$out" | grep -A1 'FAIL' | grep -v '^--' | paste - - | sed 's/\[FAIL\] //; s/  */ /g' | cut -c1-200 | sed 's/^/    /'
  if ! echo "$out" | grep -qE '(hir|sqt) tests:'; then
    [ "$n" = 0 ] && { echo "ERROR: the control did not run to its end"; status=1; }
  fi
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n was NOT CAUGHT"; status=1; fi
done
exit $status
