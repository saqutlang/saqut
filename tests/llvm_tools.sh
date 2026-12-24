#!/bin/bash
# The flags that show what LLVM does: `ir --why`, `run --perf`, `build --trace`. They only show:
# the code is the same with and without them.   usage: tests/llvm_tools.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
export ASAN_OPTIONS=verify_asan_link_order=0
export LC_ALL=C.UTF-8
unset NO_COLOR
WORK=$(mktemp -d)
PERF_PIDS=()
cleanup() {
  for pid in "${PERF_PIDS[@]}"; do rm -f "/tmp/perf-$pid.map"; done
  rm -rf "$WORK"
}
trap cleanup EXIT
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] llvm tools: $1: $3"; failures=$((failures + 1)); fi
}
run() { # arguments of saqut: $code, $out and $err
  timeout 120 "$SAQUT" "$@" >"$WORK/.out" 2>"$WORK/.err" </dev/null
  code=$?
  out=$(cat "$WORK/.out")
  err=$(cat "$WORK/.err")
}
has() { # name, text that must be in the output
  [[ "$out" == *"$2"* ]]
  check "$1" $? "no '$2' in: $out"
}
lacks() {
  [[ "$out" != *"$2"* ]]
  check "$1" $? "'$2' in: $out"
}
# the messages under the source line $1 of the file $2 (header line), one per line
messages() {
  awk -v file="$2" -v line="$1" '/^[^ ]/ { current = $0; on = 0; next }
    /^ *[0-9]+ \|/ { on = (current == file && $1 == line); next } on { sub(/^ +/, ""); print }' "$WORK/.out"
}
refused() { # name, text of the message, arguments
  local name=$1 text=$2
  shift 2
  run "$@"
  [ "$code" = 2 ] && [[ "$err" == *"$text"* ]] && [ -z "$out" ]
  check "$name" $? "exit $code, out '$out', err '$err'"
}

# ======== ir --why
cat > loops.sqt <<'SQT'
long big(a : long[], b : long[]) {
    let s : long = 0;
    for (let i : int = 0; i < a.length; i += 1) { s += a[i]; } for (let x : double = 0.0; x < 100.0; x += 0.5) { b[0] += x as long; }
    for (let i : int = 0; i < a.length; i += 1) {
        for (let j : int = 0; j < b.length; j += 1) {
            s += (a[i] * b[j]) % (7 as long);
        }
    }
    return s;
}
double sum(list : double[]) {
    let s : double = 0.0;
    for (let x : double in list) {
        s += x;
    }
    return s;
}
T count<T>(list : T[], last : T) {
    let n : int = 0;
    for (let i : int = 0; i < list.length; i += 1) { n += i; }
    print(n as string);
    return last;
}
int small(x : int) { return x + 1; }
int main() {
    let a : long[] = [];
    let d : double[] = [];
    let n : int[] = [];
    for (let i : int = 0; i < 100; i += 1) { a.push(i as long); d.push(i as double); n.push(i); }
    print(big(a, a) as string);
    print(sum(d) as string);
    print(count(n, small(1)) as string);
    print(count(d, 1.0) as string);
    return 0;
}
SQT
run ir loops.sqt --why
check "why: ends well" "$code" "exit $code, $err"
has "why: the file is named" "loops.sqt"
has "why: the source line stands once, without its indent" "   13 | for (let x : double in list) {"
[ "$(grep -c '^   13 |' .out)" = 1 ]
check "why: a source line once" $? "$out"
[ "$(messages 13 loops.sqt | grep -c 'adding floating-point numbers in another order')" = 1 ]
check "why: the reason of a for-in loop is on its line" $? "$out"
grep -q '^        + vectorized: [0-9]* values at a time$' .out
check "why: a vectorized loop" $? "$out"
has "why: an inlined call" "+ inlined: 'small' is copied here"
has "why: a call that is too big" "- not inlined: 'big' is too big (LLVM's cost "
[ "$(awk -F'|' '/^ *[0-9]+ \|/ { print $1 + 0 }' .out)" = "$(awk -F'|' '/^ *[0-9]+ \|/ { print $1 + 0 }' .out | sort -n)" ]
check "why: sorted by line" $? "$out"
[ -z "$(awk '/^ *[0-9]+ \|/ { n++; next } /^        / { if (seen[n, $0]++) print }' .out)" ]
check "why: a message once on a line" $? "$out"
messages 3 loops.sqt | grep -q '^+ vectorized' && messages 3 loops.sqt | grep -q '^- not vectorized'
check "why: two loops on one line, one of each" $? "$(messages 3 loops.sqt)"
[ -n "$(messages 20 loops.sqt)" ] && [ "$(messages 20 loops.sqt | sort | uniq -d)" = "" ]
check "why: a generic function is told once" $? "$(messages 20 loops.sqt)"
! grep -qE 'sqt\.|<std>|format\.sqt|rt_|NoDefinition' .out
check "why: no symbol, no standard library, no runtime" $? "$out"
grep -vE '^( *[0-9]+ \| |        [+-] |[^ ]+$)' .out | grep -q .
[ $? = 1 ]
check "why: nothing but the list" $? "$out"

run ir loops.sqt --why --fn sum
has "why --fn: the function" "   13 | for (let x : double in list)"
lacks "why --fn: not the others" "   29 |"
lacks "why --fn: not the others either" "   30 |"
run ir loops.sqt --why --fn nothing
[ "$code" = 1 ] && [[ "$err" == *"no function 'nothing'"* ]] && [ -z "$out" ]
check "why --fn: an unknown function" $? "exit $code, $err"

refused "why: not with --asm" "--why does not go with --asm" ir loops.sqt --why --asm
refused "why: not with --debug" "--why does not go with --asm or --debug" ir loops.sqt --why --debug
refused "why: not run" "--why belongs to ir" run loops.sqt --why
refused "why: not build" "--why belongs to ir" build loops.sqt -o never --why
refused "why: not check" "--why belongs to ir" check loops.sqt --why
refused "why: not exec" "--why belongs to ir" exec "print(1);" --why

printf 'int main() {\n    return "no";\n}\n' > wrong.sqt
run ir wrong.sqt --why
[ "$code" = 1 ] && [ -z "$out" ] && [[ "$err" == *"wrong.sqt:2"* ]]
check "why: a program with an error" $? "exit $code, $out $err"
printf 'int main() {\n    return 0;\n}\n' > empty.sqt
run ir empty.sqt --why
[ "$code" = 0 ] && [[ "$out" == "nothing to report:"* ]]
check "why: an empty program" $? "exit $code, $out"

mkdir lib
cat > lib/other.sqt <<'SQT'
export double total(list : double[]) {
    let s : double = 0.0;
    for (let x : double in list) { s += x; }
    return s;
}
SQT
cat > two.sqt <<'SQT'
import { total } from "lib/other.sqt";
int main() {
    let d : double[] = [1.0, 2.0];
    for (let i : int = 0; i < 100; i += 1) { d.push(i as double); }
    print(total(d) as string);
    return 0;
}
SQT
run ir two.sqt --why
has "why: the imported file of the program" "lib/other.sqt"
[ -n "$(messages 3 lib/other.sqt)" ] && [ -n "$(messages 5 two.sqt)" ]
check "why: two files, each with its lines" $? "$out"

# the code that is analysed is the code that is built
plain() { grep -vE '^(!|;|source_filename|[[:space:]]*#dbg|$)' | sed -E 's/,? ![a-z.]+ ![0-9]+//g; s/ ![0-9]+//g'; }
for file in loops.sqt two.sqt; do
  "$SAQUT" ir "$file" --dump-llvm 2>&1 >/dev/null | plain >without.ll
  "$SAQUT" ir "$file" --why --dump-llvm 2>&1 >/dev/null | plain >with.ll
  [ -s without.ll ] && cmp -s without.ll with.ll
  check "why: $file is optimized to the same code" $? "$(diff without.ll with.ll | head -5)"
done

# ======== run --perf
cat > perf.sqt <<'SQT'
class Panel {
    public w : int;
    Panel(w : int) { this.w = w; }
    public int rect(n : int) {
        let s : int = 0;
        for (let i : int = 0; i < n; i += 1) { s = (s * 31 + this.w + i) % 1000003; }
        for (let i : int = 0; i < n; i += 1) { s = (s * 33 + this.w + i) % 999983; }
        for (let i : int = 0; i < n; i += 1) { s = (s * 35 + this.w + i) % 999979; }
        for (let i : int = 0; i < n; i += 1) { s = (s * 37 + this.w + i) % 999961; }
        return s;
    }
}
int main() {
    let p : Panel = new Panel(2);
    let x : int = 0;
    for (let i : int = 0; i < 20; i += 1) { x = p.rect(x % 100 + i) + p.rect(i); }
    print(x as string);
    return 0;
}
SQT
# with_map <what to put at /tmp/perf-<pid>.map before saqut starts> <arguments>: `exec` keeps the pid
with_map() {
  local before=$1
  shift
  timeout 120 sh -c 'echo $$ >pid; '"$before"'; exec "$0" "$@"' "$SAQUT" "$@" >.out 2>.err </dev/null
  code=$?
  out=$(cat .out)
  err=$(cat .err)
  pid=$(cat pid)
  PERF_PIDS+=("$pid")
  map=/tmp/perf-$pid.map
}
run run perf.sqt
expected=$out
with_map : run perf.sqt --perf
[ "$code" = 0 ] && [ "$out" = "$expected" ] && [ -z "$err" ]
check "perf: the program runs as without it" $? "exit $code, $out $err"
[ -s "$map" ] && ! grep -qvE '^[0-9a-f]+ [0-9a-f]+ .+$' "$map"
check "perf: address, size and name in every line" $? "$(cat "$map")"
for name in main Panel.rect; do
  [ "$(awk -v name="$name" '$3 == name' "$map" | wc -l)" = 1 ]
  check "perf: $name is there once, by its name in the source" $? "$(cat "$map")"
done
! grep -q 'sqt\.' "$map"
check "perf: no symbol names" $? "$(cat "$map")"
[ "$(stat -c %a "$map")" = 600 ]
check "perf: only the owner reads the map" $? "$(stat -c %a "$map")"
# no two functions share an address: each range is where its own code is
previous=0
overlap=0
while read -r address size _; do
  [ $((16#$address)) -ge "$previous" ] && [ $((16#$size)) -gt 0 ] || overlap=1
  previous=$((16#$address + 16#$size))
done < <(awk '{ printf "%016s %s\n", $1, $2 }' "$map" | tr ' ' 0 | sed -E 's/^(.{16})0/\1 /' | sort)
check "perf: the ranges do not overlap" "$overlap" "$(cat "$map")"

with_map 'echo mine >/tmp/perf-$$.map' run perf.sqt --perf
[ "$code" = 0 ] && [ "$out" = "$expected" ] && [ "$(cat "$map")" = mine ]
check "perf: an existing file is left alone" $? "exit $code, $(cat "$map")"
[[ "$err" == "saqut: warning: cannot write /tmp/perf-$pid.map: "* ]] && [ "$(wc -l <.err)" = 1 ]
check "perf: and one warning line says so" $? "$err"
echo target >target
with_map 'ln -s '"$WORK"'/target /tmp/perf-$$.map' run perf.sqt --perf
[ "$code" = 0 ] && [ "$out" = "$expected" ] && [ "$(cat target)" = target ] && [ -L "$map" ]
check "perf: a link is not written through" $? "exit $code, $(cat target)"
[[ "$err" == *"cannot write"* ]]
check "perf: a link is warned about" $? "$err"
with_map 'ln -s '"$WORK"'/nowhere /tmp/perf-$$.map' run perf.sqt --perf
[ "$code" = 0 ] && [ ! -e nowhere ]
check "perf: a link to no file makes none" $? "exit $code"

refused "perf: not build" "--perf belongs to run" build perf.sqt -o never --perf
refused "perf: not ir" "--perf belongs to run" ir perf.sqt --perf
refused "perf: not bench" "--perf belongs to run" bench perf.sqt --perf
refused "perf: not exec" "--perf belongs to run" exec "print(1);" --perf
run --help
has "help: how to use --perf" "perf record saqut run app.sqt --perf"
has "help: --why" "--why"
has "help: --trace" "--trace"

echo "llvm tools: $checks checks, $failures failed"
[ "$failures" = 0 ]
