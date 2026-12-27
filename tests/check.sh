#!/bin/bash
# `saqut check` (DECISIONS.md K-186): the warnings about code that does nothing and, in the second
# half, what LLVM's notes say about loops.   usage: tests/check.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
ROOT=$(cd "$(dirname "$0")/.." && pwd)
export ASAN_OPTIONS=verify_asan_link_order=0
export LC_ALL=C
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] check: $1: $3"; failures=$((failures + 1)); fi
}
run() { # arguments: $code, $out, $err
  timeout 120 "$SAQUT" "$@" >.out 2>.err </dev/null
  code=$?
  out=$(cat .out)
  err=$(cat .err)
}
# the lines of `file` that have a warning with this code, as "4,9 "
lines() { grep -E "^$1:[0-9]+:[0-9]+: warning: .*\[$2\]\$" .err | cut -d: -f2 | tr '\n' ' '; }
# compiles `file` and expects exactly these lines for the code
expect() { # name, code, lines
  local got
  got=$(lines "$file" "$2")
  [ "$got" = "$3" ]
  check "$1" $? "$2 on lines '$got', expected '$3'
$err"
}

cat >unused.sqt <<'SQT'
class Door { public n : int = 0; }
struct Point { x : int; }
int apply(h : int()) { return h(); }
void main() {
    let never : int = 1;
    let written : int = 0;
    written = 2;
    written += 3;
    const fixed : int = 5;
    let late : int;
    late = 3;
    let point : Point = {x = 1};
    let _skipped : int = 4;
    let door : Door = new Door();
    let doors : Door[] = [door];
    let seen : int = 7;
    print(apply(int() { return seen; }));
    let changed : Point = {x = 1};
    changed.x = 2;
    let shadow : int = 1;
    { let shadow : int = shadow + 1; }
    for (let i : int = 0; i < 2; i += 1) { let inside : int = i; }
    for (const each : int in [1]) { }
    let index : int = 0;
    let cells : int[] = [0];
    cells[index] = 1;
    let all : int[] = for (let j : int = 0; j < 2; j += 1) { yield j; };
    let channelled : channel<int> = channel<int>(1);
    let fromCatch : int = 0;
    print(int.parse("1") catch e { yield fromCatch; });
}
SQT
file=unused.sqt
run check $file
[ "$code" = 0 ] && [ -z "$out" ]; check "warnings do not fail the check" $? "$code $out"
expect "unread locals" UnusedVariable "5 6 9 10 12 21 22 27 "
[[ "$err" == *"\`never\` is never read"*"hint: remove it, or start its name with \`_\`"* ]]
check "the text of the warning" $? "$err"

# a lambda that only writes; a name only hidden by an inner one; one per generic body
cat >generic.sqt <<'SQT'
void twice<T>(value : T) {
    let unused : int = 1;
}
void main() {
    twice<int>(1);
    twice<string>("a");
    let outer : int = 1;
    for (const outer : int in [2]) { print(outer); }
}
SQT
file=generic.sqt
run check $file
expect "a generic body warns once; a loop variable hides" UnusedVariable "2 7 "

printf 'export struct Kind { x : int; }\nexport int used() { return 1; }\nexport int idle() { return 2; }\nexport const LIMIT : int = 3;\nexport enum Color { Red }\n' >lib.sqt
printf 'import { used, idle, Kind, LIMIT, Color as Paint } from "lib.sqt";\nimport { used as _kept } from "lib.sqt";\nvoid f(k : Kind) { print(used() + Color.idle); }\nvoid main() { print(Paint.Red); }\n' >imports.sqt
sed -i 's/ + Color.idle//' imports.sqt
file=imports.sqt
run check $file
[ "$(grep -o '`[A-Za-z]*` is imported' .err | tr '\n' ' ')" = '`idle` is imported `LIMIT` is imported ' ]
check "unused imports, a type and an alias are uses" $? "$code $err"

cat >dead.sqt <<'SQT'
int first() {
    return 1;
    print("a");
    print("b");
}
int forever() {
    while (true) { }
    return 0;
}
void leaves() {
    while (true) { break; }
    print(1);
    while (true) { for (;;) { break; } }
    print(2);
}
void jumps() {
    for (const v : int in [1]) {
        continue;
        print(v);
    }
    for (let i : int = 0; i < 2; i += 1) {
        if (i == 0) { break; } else { continue; }
        print(i);
    }
}
void forThenReturn() {
    for (;;) { }
    return;
}
void collects() {
    let all : int[] = for (let i : int = 0; i < 2; i += 1) { yield i; yield i; };
    let one : int = if (all.length > 0) { yield 1; print(9); } else { yield 2; };
    print(one);
}
void half(n : int) {
    if (n > 0) { return; }
    print(n);
}
void main() { }
SQT
file=dead.sqt
run check $file
expect "unreachable code" UnreachableCode "3 14 19 23 28 32 "

printf 'int main() { let a : int = 1; let b : int = "x"; return 0; }\n' >broken.sqt
run check broken.sqt
[ "$code" = 1 ] && [[ "$err" == *"error: cannot initialize"* ]] && [ "$(grep -c UnusedVariable .err)" = 2 ]
check "a type error keeps the warnings" $? "$code $err"
printf 'int main() { let a : int = 1; print( ; return a }\n' >syntax.sqt
run check syntax.sqt
[ "$code" = 1 ] && [[ "$err" != *Unused* ]]; check "a file that does not parse has no such warnings" $? "$code $err"

printf 'int main() { let a : int = 1; print("ran"); return 0; }\n' >runs.sqt
run run runs.sqt
[ "$code" = 0 ] && [ "$out" = ran ] && [[ "$err" == *UnusedVariable* ]]; check "run warns and runs" $? "$code $out $err"
run build runs.sqt -o runs.elf
[ "$code" = 0 ] && [[ "$err" == *UnusedVariable* ]]; check "build warns" $? "$code $err"
printf 'import { Map } from "map";\nvoid main() { let m : Map<string, int> = new Map<string, int>(); m.set("a", 1); }\n' >std.sqt
run check std.sqt
[ "$code" = 0 ] && [ -z "$err" ]; check "nothing about the standard library" $? "$code $err"

echo "check: $checks checks, $failures failed"
[ "$failures" = 0 ]
