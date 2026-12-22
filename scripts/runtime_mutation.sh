#!/bin/bash
# Runtime mutation sweep (T-B, B5): SAQUT_COMPILER_MUTATE=N breaks one rule of the isolate heap / stacks, and the
# C++ unit tests or the stack-overflow test of `saqut-tests all` must notice it. The binary must be built with
# -DSAQUT_MUTATION_TESTS=ON.   usage: scripts/runtime_mutation.sh [saqut-path]   (default build-mutation/saqut)
#  174 a size class one step too small           175 the live count of a page never drops (an empty page is never returned)
#  176 heapDestroy skips the large objects       177 an array grows in the running isolate's heap, not its own
#  178 every global gets the same offset (sqt)   179 no guard region below the stack (tests/hir/stack_overflow.hir)
#  185 an empty page is always unmapped, the idle pool is never used
#  188 the process-wide empty page pool refuses every page
#  190 a panic in a spawned thread ends the program  191 `main` does not wait for the threads
#  203 a graph that is referenced elsewhere is moved anyway
#  204 a stack overflow in a spawned thread ends the program
#  209 callbacks run while their thread is busy    210 callbacks survive a panic of their thread (all sqt)
#  223 a parking thread does not check its wake-up token again   224 a yielding thread queues itself
#      while it still runs   225 no sleeping worker is woken for new work
#  226 all move checks share one set of work lists (223-226: the 4-worker runs of sqt)
# Exit code: 1 if the control is not clean or a mutation is not caught.
SQ=${1:-build-mutation/saqut}
TESTS="$(dirname "$SQ")/saqut-tests"
if [ ! -x "$TESTS" ]; then echo "ERROR: no $TESTS (build the saqut-tests target)"; exit 1; fi
status=0
for n in 0 174 175 176 177 178 179 185 188 190 191 203 204 209 210 223 224 225 226; do
  suite=all
  [ "$n" = 178 ] && suite=sqt
  [ "$n" = 179 ] && suite=hir
  case $n in 190|191|203|204|209|210|223|224|225|226) suite=sqt ;; esac
  out=$(SAQUT_COMPILER_MUTATE=$n timeout 1500 "$TESTS" $suite 2>&1)
  code=$?
  fails=$(echo "$out" | grep -c '\[FAIL\]')
  [ "$code" != 0 ] && [ "$fails" = 0 ] && fails=1 # a crash counts as caught
  echo "RUNTIME-MUT $n: $fails failed (exit $code)"
  echo "$out" | grep '\[FAIL\]' | head -3 | sed 's/^ */    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n was NOT CAUGHT"; status=1; fi
done
exit $status
