#!/bin/bash
# CLI-level tests of `saqut <file>.sqt` (issue #312, extra step B): exit codes, output, error paths.
# usage: tests/sqt_cli.sh <path-to-saqut>
SAQUT=${1:-build/saqut}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
failures=0
check() { # name, condition result (0 = ok), detail
  if [ "$2" != 0 ]; then echo "  [FAIL] sqt-cli: $1: $3"; failures=$((failures + 1)); fi
}

# hello world: the output is byte for byte `Hello, world` + newline, exit code 0
out=$("$SAQUT" "$ROOT/examples/hello.sqt"); code=$?
[ "$out" = "Hello, world" ]; check "hello output" $? "got: $out"
[ "$code" = 0 ]; check "hello exit code" $? "got: $code"
[ "$("$SAQUT" "$ROOT/examples/hello.sqt" | od -An -c | tr -d ' \n')" = 'Hello,world\n' ]; check "hello bytes" $? "newline handling"
[ "$("$SAQUT" run "$ROOT/examples/hello.sqt")" = "Hello, world" ]; check "run subcommand" $? "saqut run x.sqt"

# main's return value is the exit code
printf 'int main() { return 7; }\n' > "$WORK/seven.sqt"
"$SAQUT" "$WORK/seven.sqt"; code=$?
[ "$code" = 7 ]; check "exit code 7" $? "got: $code"
printf 'int main() { return 0; }\n' > "$WORK/zero.sqt"
"$SAQUT" "$WORK/zero.sqt"; [ "$?" = 0 ]; check "exit code 0" $? ""
printf 'int main() { return 300; }\n' > "$WORK/wide.sqt"
"$SAQUT" "$WORK/wide.sqt"; code=$?
[ "$code" = 44 ]; check "exit code is truncated by the OS to 8 bits (300 -> 44)" $? "got: $code"

# a panic keeps the runtime's panic exit code (101) and message
printf 'int main() { let a : int = 0; print(1 / a); return 0; }\n' > "$WORK/panic.sqt"
err=$("$SAQUT" "$WORK/panic.sqt" 2>&1 >/dev/null); code=$?
[ "$code" = 101 ]; check "panic exit code" $? "got: $code"
echo "$err" | grep -q "panic: division by zero"; check "panic message" $? "got: $err"

# a missing file: a clear message and a non-zero exit code
err=$("$SAQUT" "$WORK/missing.sqt" 2>&1); code=$?
[ "$code" != 0 ]; check "missing file exit code" $? "got: $code"
echo "$err" | grep -q "cannot open file '$WORK/missing.sqt'"; check "missing file message" $? "got: $err"

# an empty file has no main
: > "$WORK/empty.sqt"
err=$("$SAQUT" "$WORK/empty.sqt" 2>&1); code=$?
[ "$code" = 1 ]; check "empty file exit code" $? "got: $code"
echo "$err" | grep -q "no main function"; check "empty file message" $? "got: $err"

# a syntax error: located, and the program never runs
printf 'int main() {\n    print("never");\n    let a;\n    return 0;\n}\n' > "$WORK/bad.sqt"
out=$("$SAQUT" "$WORK/bad.sqt" 2>"$WORK/bad.err"); code=$?
[ "$code" = 1 ]; check "syntax error exit code" $? "got: $code"
[ -z "$out" ]; check "a program with a compile error does not run" $? "stdout: $out"
grep -q "bad.sqt:3:9: error:" "$WORK/bad.err"; check "syntax error location" $? "$(cat "$WORK/bad.err")"

# #332 step 1: only an assigned parameter gets the entry retain + owned local copy; a parameter that
# is never assigned stays borrowed (DECISIONS.md K-39), so its function contains no retain at all
printf 'string keep(p : string) { return p + "!"; }\nstring change(p : string) { p = p + "?"; return p; }\nint main() { print(keep("a")); print(change("b")); return 0; }\n' > "$WORK/borrow.sqt"
hir=$("$SAQUT" "$WORK/borrow.sqt" --dump-hir)
keep=$(echo "$hir" | sed -n '/^func string @sqt.keep/,/^}/p')
change=$(echo "$hir" | sed -n '/^func string @sqt.change/,/^}/p')
[ -n "$keep" ] && ! echo "$keep" | grep -q 'retain'; check "unassigned parameter: no entry retain" $? "$keep"
echo "$change" | grep -q 'retain string %p' && echo "$change" | grep -q 'copy string %p'
check "assigned parameter: entry retain + local copy" $? "$change"

# for-each reads its elements without a bounds check (K-77): only the unchecked reads appear in the
# lowered loop, never `array_get` / `string_get`; the length-change check stays (L-6.7)
printf 'int main() {\n    let a : int[] = [1, 2];\n    let t : int = 0;\n    for (const e : int in a) { t = t + e; }\n    for (const c : uint in "a\xc3\xa7") { t = t + 1; }\n    for (const b : byte in "ab".bytes()) { t = t + 1; }\n    print(t);\n    return 0;\n}\n' > "$WORK/each.sqt"
hir=$("$SAQUT" "$WORK/each.sqt" --dump-hir)
echo "$hir" | grep -q 'array_get_unchecked'; check "array for-each uses array_get_unchecked" $? "$hir"
echo "$hir" | grep -q 'string_get_unchecked'; check "string for-each uses string_get_unchecked" $? "$hir"
! echo "$hir" | grep -q -E '\b(array_get|string_get) '; check "for-each has no bounds-checked read" $? "$(echo "$hir" | grep -E '\b(array_get|string_get) ')"
echo "$hir" | grep -q 'rt_panic_at'; check "array for-each keeps its length-change check" $? "$hir"

# a global initializer that panics ends the program before main runs: main prints nothing (K-72)
"$SAQUT" "$ROOT/tests/sqt/panic_global_init.sqt" >"$WORK/init.out" 2>"$WORK/init.err"; code=$?
[ "$code" = 101 ]; check "panicking initializer exit code" $? "got: $code"
[ ! -s "$WORK/init.out" ]; check "main does not run after a panicking initializer" $? "stdout: $(cat "$WORK/init.out")"
grep -q "panic: division by zero" "$WORK/init.err"; check "panicking initializer message" $? "$(cat "$WORK/init.err")"

# globals live in the isolate's block (B4): reached through the stack pointer, no static `global.` symbol is left
llvm=$("$SAQUT" run "$ROOT/tests/hir/global_basic.hir" --dump-llvm 2>&1)
echo "$llvm" | grep -q 'movq %rsp'; check "global access reads the isolate from the stack pointer" $? "$(echo "$llvm" | grep -m3 global)"
! echo "$llvm" | grep -q '@global\.'; check "no static global symbol is emitted" $? "$(echo "$llvm" | grep -m3 '@global\.')"

# the scheduler test seed (SAQUT_SCHED_SEED) picks threads at random but the result of a joined program stays the same
for seed in 1 2 3 4 5 6 7 8; do
  got=$(SAQUT_SCHED_SEED=$seed "$SAQUT" run "$ROOT/tests/hir/thread_spawn_join.hir" 2>&1 | tr '\n' ' ')
  [ "$got" = "4 3000 1 " ]; check "seed $seed: the joined threads add up to 3000" $? "got: $got"
done

# --preempt=off emits no safepoint code; the default keeps the cold call that the optimizer must not see through
on=$("$SAQUT" run "$ROOT/tests/hir/safepoint_basic.hir" --dump-llvm 2>&1 | grep -c 'rt_yield_preempted')
off=$("$SAQUT" run "$ROOT/tests/hir/safepoint_basic.hir" --dump-llvm --preempt=off 2>&1 | grep -c 'rt_yield_preempted')
[ "$on" -gt 0 ] && [ "$off" = 0 ]; check "safepoint code: on=$on off=$off" $? ""

# K-103 forbids memory attributes on a polled function and on the yield call: no nosync / nofree / readonly / memory(...)
poll=$("$SAQUT" run "$ROOT/tests/hir/safepoint_basic.hir" --dump-llvm 2>&1)
group=$(echo "$poll" | grep '^define.* @main(' | sed 's/.* #\([0-9]*\) {.*/\1/')
yieldgroup=$(echo "$poll" | grep '^declare.*@rt_yield_preempted' | sed 's/.* #\([0-9]*\)$/\1/')
! echo "$poll" | grep -E "^attributes #($group|$yieldgroup) " | grep -qE 'nosync|nofree|readonly|readnone|memory\(|argmemonly|inaccessiblememonly'
check "a polled function and the yield call carry no memory attributes (K-103)" $? "$(echo "$poll" | grep -E "^attributes #($group|$yieldgroup) " | cut -c1-120)"

# K-120/6: a thread that never ends keeps `main`'s end waiting; the first Ctrl-C does not end it, the second does (130)
"$SAQUT" run "$ROOT/tests/cli/thread_hang.sqt" >/dev/null 2>&1 &
hang=$!
sleep 1; kill -INT $hang 2>/dev/null; sleep 0.5
kill -0 $hang 2>/dev/null; check "the first SIGINT does not end a hanging shutdown" $? ""
kill -INT $hang 2>/dev/null; sleep 0.5
if kill -0 $hang 2>/dev/null; then kill -9 $hang; check "the second SIGINT ends the shutdown" 1 "still running"; else wait $hang; [ "$?" = 130 ]; check "the second SIGINT exits with 130" $? ""; fi

# K-103: without preemption the spinning thread keeps the only processor: the program hangs, no deadlock report
out="$(ASAN_OPTIONS=verify_asan_link_order=0 timeout 3 stdbuf -oL "$SAQUT" "$ROOT/tests/cli/thread_preemption_off.sqt" --preempt=off 2>&1)"; code=$?
[ "$code" = 124 ] && [ "$out" = "spawned" ]; check "--preempt=off leaves a spinning thread running" $? "$code $out"

# what was printed before the stack of `main` overflows is written, also into a pipe (mutation 204)
printed=$(ASAN_OPTIONS=verify_asan_link_order=0 timeout 60 "$SAQUT" "$ROOT/tests/cli/overflow_after_print.sqt" 2>/dev/null | cat)
[ "$printed" = "before" ]; check "a stack overflow keeps what was printed" $? "$printed"
# a thread whose stack overflows inside `print` does not keep the lock of stdout (mutation 234 hangs here)
SAQUT_WORKERS=4 ASAN_OPTIONS=verify_asan_link_order=0 timeout 60 "$SAQUT" "$ROOT/tests/cli/print_overflow.sqt" >/dev/null 2>&1; code=$?
[ "$code" = 0 ]; check "a stack overflow inside print does not block the other threads" $? "$code"

# K-121/8: an open channel with a callback is a wake source: the program waits, no deadlock report
out="$(ASAN_OPTIONS=verify_asan_link_order=0 timeout 3 stdbuf -oL "$SAQUT" "$ROOT/tests/cli/thread_callback_waits.sqt" 2>&1)"; code=$?
[ "$code" = 124 ] && [ "$out" = "registered" ]; check "an open callback channel keeps the program waiting" $? "$code $out"

# K-121/14: which dead locals are let go is decided by the frontend, so every level and mode gives the same result
for program in "$ROOT"/tests/sqt/thread_{dead_locals,live_local_*,unique_*,call_result*}.sqt; do
    reference=""
    for mode in -O0 -O1 -O2 --no-rc-opt --debug; do
        result="$("$SAQUT" "$program" $mode 2>/dev/null; echo "rc=$?")"
        [ -z "$reference" ] && reference="$result"
        [ "$result" = "$reference" ]; check "$(basename "$program") gives the same result with $mode" $? "$result"
    done
done

# generics that would need endlessly many copies are a compile error even when instantiated: the
# compiler used to hang or crash on each of these
endless() { # name, program
    printf '%s\n' "$2" > "$WORK/endless.sqt"
    out="$(ASAN_OPTIONS=verify_asan_link_order=0 timeout 60 "$SAQUT" "$WORK/endless.sqt" 2>&1)"; code=$?
    [ "$code" = 1 ] && [[ "$out" == *InfiniteGeneric* ]]; check "endless generics: $1" $? "$code $out"
}
endless "class field" 'class N<T> { public n : opt<N<T[]>> = null; N() {} } int main() { let x : N<int> = new N<int>(); return 0; }'
endless "struct argument" 'struct N<T> { next : opt<N<N<T>>>; } int main() { let x : N<int> = {next = null}; return 0; }'
endless "function" 'struct W<T> { v : opt<T>; } void f<T>(x : T, n : int) { let w : W<T> = {v = x}; if (n > 0) { f(w, n - 1); } } int main() { f(1, 3); return 0; }'
endless "method" 'class A<T> { A() {} public void m(n : int) { if (n > 0) { let a : A<T[]> = new A<T[]>(); a.m(n - 1); } } } int main() { let a : A<int> = new A<int>(); a.m(2); return 0; }'
endless "channel element" 'struct N<T> { next : opt<N<T[]>>; } int main() { let c : channel<N<int>> = channel<N<int>>(1); return 0; }'

# early callback inlining never forces a recursive function, mutual recursion included: the calls
# do not multiply in the caller (backend/CallbackInlining.cpp)
printf 'int left(n : int, step : int(int)) { if (n < 2) { return step(n); } return right(n - 1, step) + right(n - 2, step); }\nint right(n : int, step : int(int)) { if (n < 2) { return step(n); } return left(n - 1, step) + left(n - 2, step); }\nint main() { print(left(20, int(x : int) { return x; }) as string); return 0; }\n' > "$WORK/tree.sqt"
[ "$("$SAQUT" "$WORK/tree.sqt")" = 6765 ]; check "mutually recursive higher order functions: result" $? ""
calls=$("$SAQUT" "$WORK/tree.sqt" --dump-llvm 2>&1 | sed -n '/^define.*@sqt.main()/,/^}/p' | grep -cE 'call .*@sqt\.(left|right)\(')
[ "$calls" -le 4 ]; check "recursive higher order functions are not forced into their caller" $? "calls in main: $calls"

# the generator of std "random" is seeded by the system: two runs differ (mutation 961)
printf 'import { randomLong } from "random";\nint main() { print(randomLong(0, 9000000000000000).toString()); return 0; }\n' > "$WORK/chance.sqt"
first=$("$SAQUT" "$WORK/chance.sqt"); second=$("$SAQUT" "$WORK/chance.sqt")
[ -n "$first" ] && [ "$first" != "$second" ]; check "random is seeded anew at every run" $? "$first $second"

# sys, terminal and os as the command line and the environment decide them (K-139, K-140)
cat > "$WORK/args.sqt" <<'SQT'
import { args, env } from "sys";
int main() {
    for (const arg : string in args()) { print("<" + arg + ">"); }
    let value : opt<string> = env("SAQUT_CLI_VALUE");
    print("=" + (value ?? "-unset-") + "=");
    return 0;
}
SQT
got=$(env -u SAQUT_CLI_VALUE "$SAQUT" run "$WORK/args.sqt" -- a 'b c' '' -- --debug -- )
[ "$got" = $'<a>\n<b c>\n<>\n<-->\n<--debug>\n<-->\n=-unset-=' ]; check "program arguments after the first --" $? "$got"
got=$(env -u SAQUT_CLI_VALUE "$SAQUT" "$WORK/args.sqt" -- -O9 x.sqt)
[ "$got" = $'<-O9>\n<x.sqt>\n=-unset-=' ]; check "program arguments without run" $? "$got"
got=$(env -u SAQUT_CLI_VALUE "$SAQUT" "$WORK/args.sqt" --)
[ "$got" = "=-unset-=" ]; check "nothing after --" $? "$got"
got=$(SAQUT_CLI_VALUE='a=b=' "$SAQUT" "$WORK/args.sqt")
[ "$got" = '=a=b==' ]; check "environment value with =" $? "$got"
# `NAME=a` is not a variable, though getenv would find one in `NAME=a=b`
printf 'import { env } from "sys";\nint main() { print(env("SAQUT_CLI_VALUE=a") ?? "none"); return 0; }\n' > "$WORK/name.sqt"
got=$(SAQUT_CLI_VALUE='a=b' "$SAQUT" "$WORK/name.sqt")
[ "$got" = none ]; check "environment name with =" $? "$got"
got=$(SAQUT_CLI_VALUE= "$SAQUT" "$WORK/args.sqt")
[ "$got" = '==' ]; check "empty environment value is not null" $? "$got"
got=$(SAQUT_CLI_VALUE=$'\xff\xfe' "$SAQUT" "$WORK/args.sqt" -- $'\x80z' | od -An -tx1 | tr -d ' \n')
[ "$got" = 3c807a3e0a3dfffe3d0a ]; check "bytes that are not UTF-8" $? "$got"

printf 'import { isTTY } from "terminal";\nint main() { if (isTTY()) { return 5; } return 6; }\n' > "$WORK/tty.sqt"
"$SAQUT" "$WORK/tty.sqt" | cat; [ "${PIPESTATUS[0]}" = 6 ]; check "isTTY on a pipe" $? ""
"$SAQUT" "$WORK/tty.sqt" > "$WORK/tty.out"; [ "$?" = 6 ]; check "isTTY on a file" $? ""
script -qec "'$SAQUT' '$WORK/tty.sqt'" /dev/null >/dev/null < /dev/null; [ "$?" = 5 ]; check "isTTY on a terminal" $? ""

# the user comes from the user database, not from HOME or USER
cat > "$WORK/user.sqt" <<'SQT'
import { osUser } from "os";
int main() {
    print(osUser() ?? "(none)");
    return 0;
}
SQT
got=$(env -u HOME -u LOGNAME USER=somebody-else "$SAQUT" "$WORK/user.sqt")
[ "$got" = "$(id -un)" ]; check "osUser without HOME" $? "$got"
if unshare --user --map-user=54321 --map-group=54321 true 2>/dev/null; then
    got=$(unshare --user --map-user=54321 --map-group=54321 "$SAQUT" "$WORK/user.sqt")
    [ "$got" = "(none)" ]; check "osUser without a user record" $? "$got"
else
    echo "sqt-cli: osUser without a user record NOT RUN (no user namespaces here)"
fi

# an ahead-of-time binary gets its real argv, `--` included
printf 'import { args } from "sys";\nint main() { for (const arg : string in args()) { print("<" + arg + ">"); } return 0; }\n' > "$WORK/aot.sqt"
"$SAQUT" "$WORK/aot.sqt" --dump-hir > "$WORK/aot.hir" && "$SAQUT" build "$WORK/aot.hir" -o "$WORK/aot" >/dev/null 2>&1
got=$("$WORK/aot" x -- y)
[ "$got" = $'<x>\n<-->\n<y>' ]; check "arguments of an AOT binary" $? "$got"

# `.hir` files keep working
"$SAQUT" run "$ROOT/tests/hir/fib.hir" >/dev/null 2>&1; [ "$?" = 0 ]; check "hir files still run" $? ""

if [ "$failures" = 0 ]; then echo "sqt-cli tests: all passed"; else echo "sqt-cli tests: $failures failed"; fi
exit $((failures != 0))
