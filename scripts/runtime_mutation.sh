#!/bin/bash
# Runtime mutation sweep (T-B, B5): SAQUT_COMPILER_MUTATE=N breaks one rule of the isolate heap / stacks, and the
# C++ unit tests or the stack-overflow test of `saqut test` must notice it. The binary must be built with
# -DSAQUT_MUTATION_TESTS=ON.   usage: scripts/runtime_mutation.sh [saqut-path]   (default build-mutation/saqut)
#  174 a size class one step too small           175 the live count of a page never drops (an empty page is never returned)
#  176 heapDestroy skips the large objects       177 an array grows in the running isolate's heap, not its own
#  178 every global gets the same offset (sqttest)   179 no guard region below the stack (tests/hir/stack_overflow.hir)
#  185 an empty page is always unmapped, the idle pool is never used
#  188 the process-wide empty page pool refuses every page
#  190 actor stop does nothing  191 stop does not drop the queue  192 stop does not close the children
#  193 a panic in an actor ends the program  194 `stop` is not called after a panic (all hirtest)
# Exit code: 1 if the control is not clean or a mutation is not caught.
SQ=${1:-build-mutation/saqut}
status=0
for n in 0 174 175 176 177 178 179 185 188 190 191 192 193 194; do
  suite=test
  [ "$n" = 178 ] && suite=sqttest
  [ "$n" = 179 ] && suite=hirtest
  [ "$n" -ge 190 ] && [ "$n" -le 194 ] && suite=hirtest
  out=$(SAQUT_COMPILER_MUTATE=$n timeout 1500 "$SQ" $suite 2>&1)
  code=$?
  fails=$(echo "$out" | grep -c '\[FAIL\]')
  [ "$code" != 0 ] && [ "$fails" = 0 ] && fails=1 # a crash counts as caught
  echo "RUNTIME-MUT $n: $fails failed (exit $code)"
  echo "$out" | grep '\[FAIL\]' | head -3 | sed 's/^ */    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n was NOT CAUGHT"; status=1; fi
done
exit $status
