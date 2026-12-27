#!/bin/bash
# `extern` blocks against a C library of our own (tests/ffi/probe.c): every program under `run`
# and as a built executable, then where a library is looked for.
# usage: tests/ffi.sh <path-to-saqut> [folder with full/ and partial/ libsaqutprobe.so; ffi/ next to saqut]
# SAQUT_FFI_RUN_ONLY=1: the built executables are not run. For ThreadSanitizer, which does not see
# into ahead-of-time code and reports races that are not there.
SAQUT=$(realpath "${1:-build/saqut}")
LIBRARIES=$(realpath "${2:-$(dirname "$SAQUT")/ffi}")
TESTS=$(cd "$(dirname "$0")" && pwd)
# the small quarantine: borrowed_table and handle_table measure what the runtime keeps
export ASAN_OPTIONS=verify_asan_link_order=0:quarantine_size_mb=1
unset LD_LIBRARY_PATH
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] ffi: $1: $3"; failures=$((failures + 1)); fi
}
directives() { sed -n "s|^// $1: ||p" "$2"; }

# compares what a program did with its directives. name, file
verify() {
  [ -n "${SAQUT_FFI_RUN_ONLY:-}" ] && [[ "$1" == built* ]] && return
  local expected=0 line
  [ -n "$(directives PANIC "$2")" ] && expected=101
  [ -n "$(directives EXIT "$2")" ] && expected=$(directives EXIT "$2")
  [ "$code" = "$expected" ]
  check "$1: exit code $expected" $? "exit $code, stderr: $err"
  if [ -n "$(directives OUTPUT "$2")" ] || [ "$expected" != 0 ]; then
    [ "$out" = "$(directives OUTPUT "$2")" ]
    check "$1: output" $? "$out"
  fi
  while IFS= read -r line; do
    [ -z "$line" ] || [[ "$err" == *"$line"* ]]
    check "$1: stderr has '$line'" $? "$err"
  done <<<"$(directives PANIC "$2"; directives STDERR "$2")"
}
capture() {
  # a built program: its path is not the compiler's
  if [ -n "${SAQUT_FFI_RUN_ONLY:-}" ] && [ "$1" != "$SAQUT" ] && [[ "$1" != */compiler-copy/saqut ]]; then
    return
  fi
  timeout 300 "$@" >"$WORK/.out" 2>"$WORK/.err" </dev/null # a program that never ends is a failure (124)
  code=$?
  out=$(cat "$WORK/.out")
  err=$(cat "$WORK/.err")
}

mkdir "$WORK/programs"
cp "$TESTS"/ffi/*.sqt "$LIBRARIES/full/libsaqutprobe.so" "$WORK/programs"
cd "$WORK/programs" || exit 1
PROGRAMS="values out arrays strings deep threads errors_of_thread handles ownership optional frees main_thread main_thread_callbacks callback_panic_closing borrowed optional_arrays out_handles handle_table borrowed_far borrowed_table result_panic second_struct layouts structs unions struct_text optional_frees double_close reuse reuse_many long_calls end_in_c end_exit_in_c two_blocks missing missing_function"
# a program that this script does not name would never run; `two_blocks` imports `two_blocks_other`
for program in *.sqt; do
  program=${program%.sqt}
  [[ "$program" == panic_* ]] || grep -qw -- "$program" <(grep -v '^ *#' "$TESTS/ffi.sh"; echo two_blocks_other)
  check "$program is run" $? "add it to PROGRAMS"
done
for program in $PROGRAMS panic_*; do
  program=${program%.sqt}
  # panic_many measures its own memory; ASan would keep up to 256 MB of what was freed
  few_kept=
  [ "$program" = panic_many ] && few_kept=:quarantine_size_mb=1:thread_local_quarantine_size_kb=16
  ASAN_OPTIONS="${ASAN_OPTIONS:-}$few_kept" capture "$SAQUT" run "$program.sqt"
  if [ "$program" = panic_many ] && grep -qa __tsan_init "$SAQUT"; then
    # TSan keeps some 500 bytes for every thread that ever was: only the end of the program counts
    [ "$code" = 0 ]; check "run $program" $? "exit $code"
  else
    verify "run $program" "$program.sqt"
  fi
  capture "$SAQUT" build "$program.sqt" -o "$program"
  [ "$code" = 0 ] && [[ "$err" == *" at run time: "*"libsaqutprobe.so"* ]] && [ -z "$out" ]
  check "build $program names the library" $? "exit $code, stdout: $out, stderr: $err"
  capture "./$program"
  verify "built $program" "$program.sqt"
done

for program in main_thread main_thread_callbacks panic_deadlock; do
  SAQUT_WORKERS=1 capture "$SAQUT" run $program.sqt
  verify "run $program with one worker" $program.sqt
  SAQUT_WORKERS=1 capture ./$program
  verify "built $program with one worker" $program.sqt
done

# an optional library is named apart from the needed ones
capture "$SAQUT" build optional_listed.sqt -o optional_listed
[ "$code" = 0 ] && [ "$err" = "needs at run time: libsaqutprobe.so
optional at run time: libsaqutnothing.so" ]
check "build tells the optional library apart" $? "$err"

# one worker: nothing else would run while C does
SAQUT_WORKERS=1 capture "$SAQUT" run long_calls.sqt
verify "run long_calls with one worker" long_calls.sqt
SAQUT_WORKERS=1 capture ./long_calls
verify "built long_calls with one worker" long_calls.sqt

# a fixed number of workers: the address is taken by another one while the closer is in C
for program in reuse reuse_many; do
  SAQUT_WORKERS=4 capture "$SAQUT" run $program.sqt
  verify "run $program with four workers" $program.sqt
done

for program in errors errors_handles errors_out errors_moved errors_moved_close errors_hints errors_quote errors_pointer errors_struct errors_struct_loop errors_offsets errors_offset_syntax errors_struct_text later; do
  capture "$SAQUT" check "$program.sqt"
  [ "$code" = 1 ]
  check "check $program fails" $? "exit $code"
  while IFS= read -r line; do
    [[ "$err" == *"$line"* ]]
    check "check $program says '$line'" $? "$err"
  done <<<"$(directives ERROR "$program.sqt")"
done
# `check` and `build` never open a library
rm libsaqutprobe.so
capture "$SAQUT" check values.sqt
[ "$code" = 0 ]; check "check does not load the library" $? "$err"
capture "$SAQUT" build values.sqt -o values
[ "$code" = 0 ]; check "build does not load the library" $? "$err"

# ---- where a library is looked for. The programs run from another folder, so that nothing is
# found through the current directory.
place() { # folder: a fresh program folder with both programs
  rm -rf "$WORK/$1"
  mkdir -p "$WORK/$1/lib"
  cp "$TESTS/ffi/search.sqt" "$TESTS/ffi/version.sqt" "$WORK/$1"
}
mkdir "$WORK/elsewhere" "$WORK/system" "$WORK/cwd"
cp "$LIBRARIES/partial/libsaqutprobe.so" "$WORK/system"
cp "$LIBRARIES/full/libsaqutprobe.so" "$WORK/cwd"
both() { # name, program folder, program, expected output or "missing"
  local directory
  local modes="run built"
  [ -n "${SAQUT_FFI_RUN_ONLY:-}" ] && modes=run
  for mode in $modes; do
    if [ $mode = run ]; then
      capture "$SAQUT" run "$WORK/$2/$3.sqt"
    else
      "$SAQUT" build "$WORK/$2/$3.sqt" -o "$WORK/$2/$3" >/dev/null 2>&1
      capture "$WORK/$2/$3"
    fi
    if [ "$4" = missing ]; then
      [ "$code" = 1 ] && [[ "$err" == *"a C library it needs is missing"* ]]
    else
      [ "$code" = 0 ] && [ "$out" = "$4" ]
    fi
    check "$mode: $1" $? "exit $code, stdout: $out, stderr: $err"
  done
}
cd "$WORK/elsewhere" || exit 1
place beside
cp "$LIBRARIES/full/libsaqutprobe.so" "$WORK/beside"
both "beside the program" beside search 1
place under
cp "$LIBRARIES/full/libsaqutprobe.so" "$WORK/under/lib"
both "in the program's lib folder" under search 1
place skip
cp "$LIBRARIES/partial/libsaqutprobe.so" "$WORK/skip"
cp "$LIBRARIES/full/libsaqutprobe.so" "$WORK/skip/lib"
both "a copy that lacks a function is passed over" skip search 1
both "the folder beside comes before lib/" skip version 0
LD_LIBRARY_PATH="$WORK/system" both "the system comes first" beside version 0
LD_LIBRARY_PATH="$WORK/system" both "a system copy that lacks a function is passed over" beside search 1

place nowhere
cd "$WORK/cwd" || exit 1
both "the current directory is not searched" nowhere version missing
LD_LIBRARY_PATH=":" both "nor through an empty LD_LIBRARY_PATH entry" nowhere version missing
LD_LIBRARY_PATH="." both "nor through '.' in LD_LIBRARY_PATH" nowhere version missing
cd "$WORK/elsewhere" || exit 1

place full
sed -i "s|\"libsaqutprobe.so\"|\"$WORK/cwd/libsaqutprobe.so\"|" "$WORK/full/search.sqt"
both "a full path" full search 1
sed -i "s|\"libsaqutprobe.so\"|\"$WORK/full/none/libsaqutprobe.so\"|" "$WORK/full/version.sqt"
cp "$LIBRARIES/full/libsaqutprobe.so" "$WORK/full"
both "a full path is not searched for" full version missing

# the compiler's own `lib`: for `run` only
place compiler
mkdir -p "$WORK/compiler-copy/lib"
cp "$SAQUT" "$WORK/compiler-copy/saqut"
cp "$LIBRARIES/full/libsaqutprobe.so" "$WORK/compiler-copy/lib"
capture "$WORK/compiler-copy/saqut" run "$WORK/compiler/version.sqt"
[ "$code" = 0 ] && [ "$out" = 1 ]
check "run: the compiler's lib folder" $? "exit $code, stderr: $err"

echo "ffi: $((checks - failures))/$checks checks passed"
[ "$failures" = 0 ]
