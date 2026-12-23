#!/bin/bash
# Builder mutation sweep: SAQUT_BUILDER_MUTATE=N deliberately injects a bug into the Builder (src/heavyir/Builder*.cpp/.h).
# `saqut-builder-tests` (tests/builder, tests/builder/Builder*Tests.cpp) must catch every one. The binary must be built with
# -DSAQUT_MUTATION_TESTS=ON (the normal binary has no switch).   usage: scripts/builder_mutation.sh [saqut-builder-tests-path]
#  0 control (no mutation, 0 failures expected)
#  1 swap the compare operands                  2 do not write the struct_new/obj_new field order
#  3 placeBlock inserts the block at the front  4 assignTo does not clear the %temporary name
#  5 no duplicate check in declareVariable      6 do not attach the current location
#  7 initial instructions go into the block     8 the fieldGet result type is always the first field's type
#  9 declareBlock does not search placed blocks  10 the callIndirect function operand moves to the end
# 11 functionReference type is the return type  12 constSigned truncates the value to int32
# 13 no op check in binary()                   14 replaceOperand does not write
# 15 iN/uN is not a reserved type name          16 no already-has-a-body check in beginFunction
# 17 addField accepts a duplicate field name
# Exit code: 1 if the control is not clean or one of 1..17 is not caught.
SQ=${1:-build-mutation/saqut-builder-tests}
if [ ! -x "$SQ" ]; then echo "ERROR: no $SQ (build the saqut-builder-tests target)"; exit 1; fi
status=0
for n in $(seq 0 17); do
  out=$(SAQUT_BUILDER_MUTATE=$n "$SQ" 2>&1)
  fails=$(echo "$out" | grep -c '\[FAIL\]')
  summary=$(echo "$out" | grep 'builder tests' | cut -c1-50)
  # if there is no summary line the process died: the mutation counts as caught but the crash is noted separately
  if [ -z "$summary" ]; then summary="CRASHED (the process died)"; [ "$fails" = 0 ] && fails=1; fi
  echo "BUILDER-MUT $n: $fails failed | $summary"
  echo "$out" | grep '\[FAIL\]' | sed 's/^ *\[FAIL\] builder: //' | cut -c1-110 | head -4 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n was NOT CAUGHT"; status=1; fi
done
exit $status
