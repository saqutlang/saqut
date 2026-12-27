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

# ---- opt narrowing (K-194): one problem, one warning ----
cat >nullstate.sqt <<'SQT'
opt<int> number() { return 2; }
void main() {
    let fixed : opt<int> = 1;
    print(fixed ?? 0);
    print(fixed == null);
    let found : opt<int> = number();
    if (found == null) { return; }
    print(found ?? 0);
    print(found else { yield 0; });
    let later : opt<int> = 1;
    later = number();
    print(later ?? 0);
}
SQT
file=nullstate.sqt
run check $file
[ "$code" = 0 ]; check "the null state warnings do not fail the check" $? "$code $err"
expect "an opt that can never be null" NeverNullOptional "3 "
expect "a fallback on a narrowed name" RedundantNullFallback "8 9 "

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

# ---- LLVM's notes about loops ----
# the values named by the notes of the last command, as "a b "
noted() { grep -o 'note: `[^`]*`' .err | cut -d'`' -f2 | tr '\n' ' '; }
notes() { # name, file, the values
  run check "$2"
  [ "$code" = 0 ] && [ -z "$out" ] && [ "$(noted)" = "$3" ]
  check "$1" $? "exit $code, notes '$(noted)', expected '$3'
$err"
}

cat >field.sqt <<'SQT'
class Totals { public sum : int = 0; public step : int = 3; }
void work(t : Totals, values : int[]) {
    for (let i : int = 0; i < values.length; i += 1) {
        t.sum += values[i] * t.step;
    }
}
void main() { let t : Totals = new Totals(); work(t, int.create(100, 1)); print(t.sum); }
SQT
notes "a field read on every turn" field.sqt "t.sum t.step "
[[ "$err" == "field.sqt:4:9: note: \`t.sum\` is read from memory again on every turn of this loop [RereadInLoop]
  hint: copy it into a local before the loop"* ]]
check "a note names its place and what to do" $? "$err"
sed 's/    for (let i/    let sum : int = t.sum;\n    const step : int = t.step;\n    for (let i/; s/t.sum += values\[i\] \* t.step;/sum += values[i] * step;/; s/^}$/    t.sum = sum;\n}/' field.sqt >copied.sqt
notes "copied into a local" copied.sqt ""

printf 'let hits : long = 0;\nvoid work(n : int) { for (let i : int = 0; i < n; i += 1) { if (i %% 3 == 0) { hits += 1; } } }\nvoid main() { work(100); print(hits); }\n' >global.sqt
notes "a global written in a loop" global.sqt "hits "
printf 'const STEP : int = 3;\nlong work(n : int) { let s : long = 0; for (let i : int = 0; i < n; i += 1) { if (i %% 3 == 0) { s += STEP as long; } } return s; }\nvoid main() { print(work(100)); }\n' >const.sqt
notes "a const is not read again" const.sqt ""
printf 'let factor : int = 3;\nvoid work(v : int[]) { for (let i : int = 0; i < v.length; i += 1) { v[i] += factor; } }\nvoid main() { let v : int[] = int.create(100, 1); work(v); print(v[5]); }\n' >fast.sqt
notes "a loop LLVM made fast anyway" fast.sqt ""
printf 'class Totals { public sum : int = 0; public step : int = 3; }\nvoid work(t : Totals, v : int[]) { for (let i : int = 0; i < v.length; i += 1) { t.sum += v[i] * t.step; print(t.sum); } }\nvoid main() { work(new Totals(), int.create(3, 1)); }\n' >called.sqt
notes "a loop with a call" called.sqt ""
printf 'class Totals { public step : int = 3; }\nvoid work(t : Totals, m : mutex<int>) { for (let i : int = 0; i < 100; i += 1) { lock (m as n) { n += t.step; } } }\nvoid main() { work(new Totals(), mutex<int>(0)); }\n' >locked.sqt
notes "a loop that locks on every turn" locked.sqt ""
cat >chain.sqt <<'SQT'
class S { public n : int = 1; public m : int = 2; }
class T { public s : S = new S(); }
void f(o : T, d : int[]) { for (let i : int = 0; i < 1000; i += 1) { d[i % 10] = o.s.n; } }
void main() { f(new T(), int.create(10, 0)); }
SQT
notes "of a chain only the whole is named" chain.sqt "o.s.n "
printf 'class Cell { public v : int = 1; }\nint work(cells : Cell[]) { let s : int = 0; for (let i : int = 0; i < cells.length; i += 1) { s += cells[i].v; cells[i].v = s; } return s; }\nvoid main() { print(work([new Cell(), new Cell()])); }\n' >moving.sqt
notes "a value that changes with the turn" moving.sqt ""
printf 'int work(v : int[]) { let s : int = 0; for (let i : int = 0; i < v.length; i += 1) { v[i] += s; s += 1; } return s; }\nvoid main() { print(work(int.create(100, 1))); }\n' >length.sqt
notes "the length of an array is not one" length.sqt ""

sed 's/^void work/export void work/; /^void main/d' field.sqt >library.sqt
notes "a file without main: an exported function" library.sqt "t.sum t.step "
sed '/^void main/d' field.sqt >private.sqt
notes "a file without main: another function" private.sqt "t.sum t.step "
printf 'class Totals { public sum : int = 0; }\nvoid work<T>(t : Totals, v : T[]) { for (let i : int = 0; i < v.length; i += 1) { t.sum += i; } }\n' >generic_loop.sqt
notes "a generic nobody calls has no code" generic_loop.sqt ""
printf 'import { work } from "library.sqt";\nvoid main() { }\n' >importer.sqt
run check importer.sqt
[ "$code" = 0 ] && [[ "$err" == *"library.sqt:4:9: note: "* ]]; check "a note of an imported file" $? "$code $err"
printf 'import { Map } from "map";\nimport { Set } from "set";\nvoid main() { let m : Map<int, int> = new Map<int, int>(); let s : Set<int> = new Set<int>(); for (let i : int = 0; i < 100; i += 1) { m.set(i, i); s.add(i); } for (const k : int, v : int in m) { if (s.has(k)) { print(v); } } print("a,b".split(",").join(";")); }\n' >library_loops.sqt
notes "nothing about the standard library" library_loops.sqt ""
printf 'void main() { let a : int = "x"; }\n' >wrong.sqt
sed '/^void main/d' field.sqt >>wrong.sqt
run check wrong.sqt
[ "$code" = 1 ] && [[ "$err" != *"note:"* ]]; check "with an error LLVM is not asked" $? "$code $err"

# run shows the same notes, on stderr, before the program; nothing else does
run check field.sqt; checked=$err
run run field.sqt
[ "$code" = 0 ] && [ "$out" = 300 ] && [ "$err" = "$checked" ]; check "run shows the notes of check" $? "$code '$out' $err"
"$SAQUT" field.sqt >both.txt 2>&1
[ "$(head -c 10 both.txt)" = field.sqt: ] && [ "$(tail -1 both.txt)" = 300 ]; check "the notes come before the output" $? "$(cat both.txt)"
for flags in -O0 --debug; do
  run run field.sqt $flags
  [ "$code" = 0 ] && [ "$out" = 300 ] && [[ "$err" != *"note:"* ]]; check "no notes with $flags" $? "$code $err"
done
run build field.sqt -o field.elf
[ "$code" = 0 ] && [ -z "$err" ]; check "build has no notes" $? "$code $err"
run bench field.sqt --runs 1
[[ "$err$out" != *"note:"* ]]; check "bench has no notes" $? "$code $out $err"
run ir field.sqt
[ "$code" = 0 ] && [ -z "$err" ]; check "ir has no notes" $? "$code $err"
printf 'int main() { return 7; }\n' >seven.sqt
run run seven.sqt
[ "$code" = 7 ] && [ -z "$err$out" ]; check "a program without such a loop is silent" $? "$code $err"

# `static` members: their bodies are read like any function, and a class used only for one is used
printf 'export class Lib { public static const n : int = 1; public static int one() { return 1; } }\n' >statics_lib.sqt
printf 'import { Lib } from "statics_lib.sqt";\nvoid main() { print(Lib.one()); }\n' >statics_call.sqt
run check statics_call.sqt
[ "$code" = 0 ] && [ -z "$err" ]; check "an import used for a static function" $? "$code $err"
printf 'import { Lib } from "statics_lib.sqt";\nvoid main() { print(Lib.n); }\n' >statics_const.sqt
run check statics_const.sqt
[ "$code" = 0 ] && [ -z "$err" ]; check "an import used for a static const" $? "$code $err"
cat >statics.sqt <<'SQT'
class Util {
    private static const spare : int = 5;
    public static int twice(a : int) {
        let dead : int = 1;
        return a * 2;
        print(a);
    }
}
void main() { print(Util.twice(1)); }
SQT
file=statics.sqt
run check $file
expect "an unread local of a static function" UnusedVariable "4 "
expect "unreachable code of a static function" UnreachableCode "6 "

echo "check: $checks checks, $failures failed"
[ "$failures" = 0 ]
