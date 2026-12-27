#!/bin/bash
# `saqut lint` (DECISIONS.md K-186): one case that each rule has to find and the neighbours it has
# to leave alone.   usage: tests/lint.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
export ASAN_OPTIONS=verify_asan_link_order=0
export LC_ALL=C
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] lint: $1: $3"; failures=$((failures + 1)); fi
}
run() { # arguments: $code, $out, $err
  timeout 60 "$SAQUT" "$@" >.out 2>.err </dev/null
  code=$?
  out=$(cat .out)
  err=$(cat .err)
}
found() { grep "\[$1\]\$" .out | cut -d: -f2 | tr '\n' ' '; } # the lines a rule named
expect() { # name, rule, lines
  local got
  got=$(found "$2")
  [ "$got" = "$3" ]
  check "$1" $? "$2 on lines '$got', expected '$3'
$out"
}

cat >names.sqt <<'SQT'
struct point { X : int; }
class counter { public Total : int = 0; public counter() { } public void Add(By : int) { } }
enum color { Red, Green }
interface shape { int area(); }
const MAX_SIZE : int = 1;
const maxSize : int = 1;
const MaxSize : int = 1;
struct _hidden { _Field : int; }
extern "c" { int ExternName(Value : int); }
void main() {
    let Upper : int = 1;
    let _Skip : int = 1;
    const LIMIT : int = 2;
    for (const Each : int in [1]) { }
    for (const EACH : int in [1]) { }
}
SQT
run lint names.sqt
[ "$code" = 1 ] && [ -z "$err" ]; check "findings give exit 1" $? "$code $err"
expect "types begin with a capital" type-name "1 2 3 4 "
expect "values begin with a small letter" value-name "1 2 2 2 7 11 14 "
[[ "$out" == "names.sqt:1:1: the type \`point\` should begin with a capital letter [type-name]"* ]]
check "a finding names place, text and rule" $? "$out"

{ echo "void exact() {"; for _ in $(seq 78); do echo "    print(1);"; done; echo "}";
  echo "void over() {"; for _ in $(seq 79); do echo "    print(1);"; done; echo "}"; } >long.sqt
run lint long.sqt; expect "80 lines pass, 81 do not" long-function "81 "
for _ in $(seq 1000); do echo "// ."; done >full.sqt
run lint full.sqt; [ "$code" = 0 ] && [ -z "$out" ]; check "a file of 1000 lines" $? "$code $out"
printf '// .' >>full.sqt
run lint full.sqt; expect "a file of 1001 lines, the last without a newline" long-file "1 "

cat >parameters.sqt <<'SQT'
void six(a : int, b : int, c : int, d : int, e : int, f : int) { }
void seven(a : int, b : int, c : int, d : int, e : int, f : int, g : int) { }
extern "c" { int wide(a : int, b : int, c : int, d : int, e : int, f : int, g : int); }
SQT
run lint parameters.sqt; expect "six parameters pass, seven do not" many-parameters "2 "

cat >nesting.sqt <<'SQT'
void four(n : int) {
    if (n > 0) { while (n > 1) { for (;;) { if (n > 2) { } else if (n > 3) { } } } }
}
void five(n : int) {
    if (n > 0) { while (n > 1) { for (;;) { for (const v : int in [1]) {
        if (n > 2) { if (n > 3) { } }
    } } } }
}
void chain(n : int) {
    if (n == 1) { } else if (n == 2) { } else if (n == 3) { } else if (n == 4) { } else if (n == 5) { }
}
void inner(n : int) {
    if (n > 0) { if (n > 1) { if (n > 2) { if (n > 3) {
        let f : int = run(int() { if (n > 4) { return 1; } return 0; });
    } } } }
}
SQT
run lint nesting.sqt; expect "five deep, once; chains and lambdas are not deeper" deep-nesting "6 "

cat >compare.sqt <<'SQT'
void f(x : bool, n : int) {
    let a : bool = x == true;
    let b : bool = true == x;
    let c : bool = x != false;
    let d : bool = x == false;
    let e : bool = x != true;
    let g : bool = n == 1;
}
SQT
run lint compare.sqt; expect "comparisons with a literal that add nothing" bool-compare "2 3 4 "

cat >else.sqt <<'SQT'
int f(n : int) {
    if (n == 1) { return 1; } else { print(n); }
    if (n == 2) { print(n); } else { return 2; }
    if (n == 3) { print(n); } else if (n == 4) { return 4; } else { print(n); }
    if (n == 5) { return 5; } else if (n == 6) { return 6; } else { print(n); }
    while (n > 0) {
        if (n == 7) { break; } else { print(n); }
        if (n == 8) { continue; } else if (n == 9) { print(n); }
    }
    let v : int = if (n > 0) { yield 1; } else { yield 2; };
    return v;
}
SQT
run lint else.sqt; expect "else after a block that leaves" else-after-jump "2 5 7 8 "

cat >commented.sqt <<'SQT'
// Sorts the list; then prints it.
// Usage:
//     let x : int = 1;
//     print(x);
void a() {
    // let x : int = 1;
    // print(x);
    // print(2);

    // print(only);

    /* let y : int = 2;
       print(y); */

    // Returns the total.
    // The list must not be empty;
    // it is read once;

    // print(first);
    // print(second);
    // this

    print(1); // print(2);
    print(3); // print(4);
}
/// let documented : int = 1;
/// print(documented);
void b() { }
/** let documented : int = 1;
 *  print(documented);
 */
void c() {
    // if (true) {
    //     print(1);
    // }
}
SQT
run lint commented.sqt; expect "commented out code, not prose or documentation" commented-code "6 12 33 "

printf 'void main() { let x : int = "text"; nothing(); }\nimport { a } from "missing.sqt";\n' >types.sqt
run lint types.sqt
[[ "$code" != 2 ]]; check "a type error or a missing import does not stop lint" $? "$code $err"
printf 'void Main( { ;\n' >broken.sqt
run lint broken.sqt
[ "$code" = 2 ] && [ -z "$out" ] && [[ "$err" == broken.sqt:1:*error:* ]]; check "a file that does not parse" $? "$code $out $err"
run lint nowhere.sqt
[ "$code" = 2 ] && [[ "$err" == *"cannot read 'nowhere.sqt'"* ]]; check "a missing file" $? "$code $err"
run lint notes.txt
[ "$code" = 2 ] && [[ "$err" == *"lint needs a .sqt file or a folder"* ]]; check "another kind of file" $? "$code $err"
run lint
[ "$code" = 2 ] && [[ "$err" == *"lint needs a file"* ]]; check "no file" $? "$code $err"

mkdir -p tree/inner tree/.hidden
printf 'void Upper() { }\n' >tree/inner/b.sqt
printf 'void main() { }\n' >tree/a.sqt
printf 'void Upper() { }\n' >tree/.hidden/c.sqt
printf 'void Upper() { }\n' >tree/d.txt
ln -s ../names.sqt tree/link.sqt
cp tree/inner/b.sqt before.sqt
run lint tree
[ "$code" = 1 ] && [ "$out" = 'tree/inner/b.sqt:1:1: `Upper` should begin with a small letter [value-name]' ]
check "a folder: its .sqt files, not hidden ones or links" $? "$code $out"
cmp -s before.sqt tree/inner/b.sqt; check "nothing is changed" $? "changed"
printf 'void Main( { ;\n' >tree/z.sqt
run lint tree
[ "$code" = 2 ] && [[ "$out" == *value-name* ]]; check "a broken file does not hide the others" $? "$code $out $err"

printf 'void main() { let Upper : int = 1; print(Upper); }\n' >runs.sqt
run run runs.sqt
[ "$code" = 0 ] && [ "$out" = 1 ] && [ -z "$err" ]; check "run says nothing about the look" $? "$code $err"

# `static` members
{
  printf 'class Util {\n    public static const LIMIT : int = 1;\n    public static const Bad : int = 2;\n'
  printf '    public static int Run(a : int, b : int, c : int, d : int, e : int, f : int, g : int) {\n'
  for _ in $(seq 81); do printf '        print(a);\n'; done
  printf '        return 0;\n    }\n}\n'
} >statics.sqt
run lint statics.sqt
expect "a static const may be in capitals, not mixed" value-name "3 4 "
expect "a long static function" long-function "4 "
expect "a static function with many parameters" many-parameters "4 "

echo "lint: $checks checks, $failures failed"
[ "$failures" = 0 ]
