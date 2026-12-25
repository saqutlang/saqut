#!/bin/bash
# Frontend mutation sweep: SAQUT_FRONTEND_MUTATE=N deliberately breaks src/frontend/.
# `frontendtest` (tests/frontend) must catch every one. The binary must be built with
# -DSAQUT_MUTATION_TESTS=ON (the normal binary has no switch).   usage: scripts/frontend_mutation.sh [path-to-frontendtest]
#  0 control (no mutation, 0 failures expected)
#  1 a lone CR is not a line break                2 CRLF counts as two line breaks
#  3 column is 0-based                            4 the BOM is not dropped
#  5 lineColumn: a line-start byte maps to the previous line   6 NUL byte without a diagnostic
#  7 UTF-8 second-byte range is not checked       8 diagnostic limit is one too high
#  9 nested comment depth is not counted         10 no u64 overflow check
# 11 a leading zero (007) is accepted            12 the `>` joined flag is always false
# 13 newlineBefore is never set                  14 no `{{`/`}}` escape (always an error)
# 15 unknown string escapes are accepted         16 the `///` documentation flag is off
# 17 `??` lexed as two `?`                       18 `0x` without digits is accepted
# 19 `.5` is accepted                            20 an Error token does not advance (the guard kicks in)
# 21 a string does not end at a line break
# 22 `+ -` and `* / %` on the same precedence    23 `&` binds looser than `==`
# 24 `??` is left associative                    25 comparison chains without a diagnostic
# 26 unary binds looser than `as`                27 `> >` (with a space) counts as a shift
# 28 `bool() { }` is not recognized as a lambda  30 the `?` ternary heuristic is off
# 31 catch/else do not chain                     32 `move` is allowed everywhere
# 33 `a = b = c` without a diagnostic            34 a value `if` loses its `else` branch
# 35 the `?` heuristic ignores line breaks       36 `as<mode>` accepts any name
# 40 same-offset diagnostic dedup is off         41 depth limit effectively off
# 43 the export flag is never set                44 the `Type name (` function pattern is never recognized
# 45 a missing `;` is silent                     46 a class member group loses its access level
# 47 recovery does not stop at a new line (swallows following statements)
# 48 an unsupported construct is accepted without a diagnostic   49 a type keyword before `.` is not a name (`int.max`)
# 50 for-each is not recognized                  51 `weak` is ignored silently
# 52 the printer drops the space between unary minuses (`- -x` -> `--x`)   53 the printer drops `as<mode>`
# 54 the diagnostics dump omits the hint line
# 55 empty placeholder nodes are not clamped into the parent span   56 spanFrom may invert (begin > end)
# 57 a lambda with untyped parameters (`bool(a) { }`) is not recognized
# 58 the const/let distinction of for-each is lost (always `let`)     59 a for-each variable without a type is accepted silently
# 60 the for-each index form (`const i, e : int in xs`) is accepted silently   61 a missing `in` in for-each is accepted silently
# (50 now means: for-each is never recognized, every `in` header falls back to the classic for path)
# Exit code: 1 if the control is not clean or any mutation is not caught.
FT=${1:-build-mutation/frontendtest}
if [ ! -x "$FT" ]; then echo "ERROR: no $FT (build the frontendtest target)"; exit 1; fi
# 62 `case 1, 2:` keeps only its first value (switch, DECISIONS.md L-6.6)
# 63 a second variadic parameter is accepted (DECISIONS.md L-4.7)
# 64 `virtual`/`override` on a method is dropped         65 `extends` is read but not kept in the tree
# 66 a type parameter's constraint (`<T : Equatable>`) is dropped
# 67 `let a = value` is reported by the parser although the value may show the type (L-1.1)
# 1113 the hint for a NUL byte is the one for a byte above 7F
MUTATIONS="$(seq 0 21) $(seq 22 28) $(seq 30 36) 40 41 43 44 45 46 47 48 49 50 51 52 53 54 55 56 57 58 59 60 61 62 63 64 65 66 67 1113"
status=0
for n in $MUTATIONS; do
  out=$(SAQUT_FRONTEND_MUTATE=$n timeout 120 "$FT" 2>&1)
  fails=$(echo "$out" | grep -c '\[FAIL\]')
  summary=$(echo "$out" | grep 'frontend tests' | cut -c1-50)
  # no summary line: the process died or hung; counted as caught but reported separately
  if [ -z "$summary" ]; then summary="CRASHED (process died or timed out)"; [ "$fails" = 0 ] && fails=1; fi
  echo "FRONTEND-MUT $n: $fails failed | $summary"
  echo "$out" | grep '\[FAIL\]' | sed 's/^\[FAIL\] //' | sed 's#[^ ]*/tests/frontend/##' | cut -c1-110 | awk -F: '!seen[$1]++' | head -3 | sed 's/^/    /'
  if [ "$n" = 0 ] && [ "$fails" != 0 ]; then echo "ERROR: the control (no mutation) is not clean"; status=1; fi
  if [ "$n" != 0 ] && [ "$fails" = 0 ]; then echo "ERROR: mutation $n WAS NOT CAUGHT"; status=1; fi
done
exit $status
