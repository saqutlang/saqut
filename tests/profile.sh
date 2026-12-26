#!/bin/bash
# `saqut bench --profile` (DECISIONS.md K-146): programs that spend their time in one known place,
# and programs that try to break the sampler.   usage: tests/profile.sh <path-to-saqut> [quick]
SAQUT=$(realpath "${1:-build/saqut}")
ROOT=$(cd "$(dirname "$0")/.." && pwd)
export ASAN_OPTIONS=verify_asan_link_order=0
export LC_ALL=C.UTF-8 # in some locales [a-z] does not hold `i`
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] profile: $1: $3"; failures=$((failures + 1)); fi
}
run() { # arguments of saqut: $code, $out and $err
  timeout 300 "$SAQUT" "$@" >"$WORK/.out" 2>"$WORK/.err" </dev/null
  code=$?
  out=$(cat "$WORK/.out")
  err=$(cat "$WORK/.err")
}
profile() { # file, more arguments
  run bench "$@" --profile
  check "$1: ends well" "$code" "exit $code, $err"
}
# the percent of a line of "where the time goes"; 0 when it is not there
share() {
  awk -v title="    $1 " '/^  functions/ { exit } index($0, title) == 1 { n = $NF + 0 } END { print n + 0 }' "$WORK/.out"
}
# the percent of a function, by the name the report gives it; 0 when it is not there
part() {
  awk -v name="    $1 " 'f && index($0, name) == 1 { n = substr($0, length(name) + 1) + 0 }
    /^  functions/ { f = 1 } END { print n + 0 }' "$WORK/.out"
}
sum() { # the percents of "where the time goes"
  awk '/^  where the time goes/ { f = 1; next } /^$/ { f = 0 } f { s += $NF + 0 } END { print s + 0 }' "$WORK/.out"
}
kind() { # file, title, least percent: the kind is the largest and at least that much
  profile "$1"
  local got others title
  got=$(share "$2")
  others=0
  for title in "reading letters" allocation release "cycle collector" "string concat" \
    "string compare" "string functions" "conversions (as)" decimal "array growth" \
    "array functions" "threads and locks" "files and system" "your code" other; do
    [ "$title" != "$2" ] && [ "$(share "$title")" -gt "$others" ] && others=$(share "$title")
  done
  [ "$got" -ge "$3" ] && [ "$got" -ge "$others" ]
  check "$1: $2 is first, at least $3%" $? "$out"
  [ "$(sum)" = 100 ]
  check "$1: the shares add up to 100" $? "$out"
}
at_least() { # name, value, least
  [ "$2" -ge "$3" ]
  check "$1" $? "got $2, wanted at least $3: $out"
}

cat > letters.sqt <<'SQT'
int main() {
    let text : string = "ş";
    for (let i : int = 0; i < 12; i += 1) {
        text = text + text;
    }
    let size : int = text.length;
    let found : int = 0;
    for (let round : int = 0; round < 600; round += 1) {
        for (let i : int = 0; i < size; i += 1) {
            if (text.at(i) == "a") {
                found += 1;
            }
        }
    }
    print(found as string);
    return 0;
}
SQT
cat > concat.sqt <<'SQT'
int main() {
    let piece : string = "x";
    for (let i : int = 0; i < 16; i += 1) {
        piece = piece + piece;
    }
    let total : long = 0;
    for (let i : int = 0; i < 60000; i += 1) {
        let joined : string = piece + piece;
        total += joined.byteLength as long;
    }
    print(total as string);
    return 0;
}
SQT
cat > decimals.sqt <<'SQT'
int main() {
    let total : decimal = 0;
    let factor : decimal = 1.000001;
    for (let i : int = 0; i < 20000000; i += 1) {
        total = total * factor + factor / factor;
        if (total > 1000000) {
            total = 0;
        }
    }
    print(total as string);
    return 0;
}
SQT
cat > allocations.sqt <<'SQT'
class Node {
    public value : long;
    Node() {
        this.value = 0;
    }
}
int main() {
    for (let round : int = 0; round < 600; round += 1) {
        let kept : Node[] = [];
        for (let i : int = 0; i < 20000; i += 1) {
            kept.push(new Node());
        }
    }
    return 0;
}
SQT
cat > convert.sqt <<'SQT'
int main() {
    let texts : string[] = [];
    for (let i : int = 0; i < 1000; i += 1) {
        texts.push("12345678901" + (i as string));
    }
    let total : long = 0;
    for (let round : int = 0; round < 20000; round += 1) {
        for (const text : string in texts) {
            total += text as long;
            total = total % 1000000007;
        }
    }
    print(total as string);
    return 0;
}
SQT
cat > quarter.sqt <<'SQT'
long heavy(seed : long) {
    let x : long = seed;
    for (let i : int = 0; i < 3000000; i += 1) {
        x = (x * (31 as long) + (i as long)) % (1000003 as long);
    }
    return x;
}
long light(seed : long) {
    let x : long = seed;
    for (let i : int = 0; i < 1000000; i += 1) {
        x = (x * (37 as long) + (i as long)) % (999983 as long);
    }
    return x;
}
int main() {
    let x : long = 1;
    for (let i : int = 0; i < 40; i += 1) {
        x = heavy(x) + light(x);
    }
    print(x as string);
    return 0;
}
SQT

kind letters.sqt "reading letters" 40
at_least "letters.sqt: the standard library counts for the caller" "$(part main)" 90
kind concat.sqt "string concat" 60
kind decimals.sqt decimal 60
profile allocations.sqt
at_least "allocations.sqt: allocation" "$(share allocation)" 20
at_least "allocations.sqt: allocation and release" "$(($(share allocation) + $(share release)))" 60
kind convert.sqt "conversions (as)" 50
kind quarter.sqt "your code" 90
at_least "quarter.sqt: heavy takes three quarters" "$(part heavy)" 60
[ "$(part heavy)" -le 90 ] && [ "$(part light)" -ge 10 ] && [ "$(part light)" -le 40 ]
check "quarter.sqt: light takes one quarter" $? "$out"
[[ "$out" == *"compile "* && "$out" == *"quarter.sqt:1"* && "$out" == *"quarter.sqt:8"* ]]
check "quarter.sqt: compile time and definition lines" $? "$out"
# the stages of the compilation (K-152): all of them, in order, and together the compile time
stages=$(awk '/^  compile / { total = $2 * ($3 == "s" ? 1000 : 1); f = 1; next } /functions compiled/ { exit }
  f { sum += $(NF - 1); $NF = $(NF - 1) = ""; sub(/ +$/, ""); names = names $0 ";" }
  END { print names (sum >= total * 0.8 && sum <= total * 1.02 ? "whole" : sum " of " total) }' "$WORK/.out")
[ "$stages" = "read and parse;type check;HeavyIR, LightIR;to LLVM IR;LLVM optimize;machine code;link;whole" ]
check "quarter.sqt: the stages of the compilation" $? "$stages"
grep -qE "^    functions compiled +[0-9]+   \(3 yours, 1 std, [0-9]+ generated\)$" "$WORK/.out"
check "quarter.sqt: the compiled functions (as string is the one of std)" $? "$out"

if [ "$2" = quick ]; then
  echo "profile: $checks checks, $failures failed"
  [ "$failures" = 0 ]
  exit
fi

# ---- names: a method, a generic, a lambda, a function of an imported module; inlined or not
mkdir -p "klasör adı/alt" elsewhere
cat > "klasör adı/alt/araç.sqt" <<'SQT'
export long imported(seed : long) {
    let x : long = seed;
    for (let i : int = 0; i < 2000000; i += 1) {
        x = (x * (31 as long) + (i as long)) % (1000003 as long);
    }
    return x;
}
SQT
cat > "klasör adı/ana program.sqt" <<'SQT'
import { imported } from "alt/araç.sqt";
class Work {
    Work() {}
    public long method(seed : long) {
        let x : long = seed;
        for (let i : int = 0; i < 2000000; i += 1) {
            x = (x * (33 as long) + (i as long)) % (999983 as long);
        }
        return x;
    }
}
T generic<T>(value : T) {
    let x : long = 1;
    for (let i : int = 0; i < 2000000; i += 1) {
        x = (x * (35 as long) + (i as long)) % (999979 as long);
    }
    if (x == (0 as long)) {
        print("never");
    }
    return value;
}
long apply(seed : long, step : long(long)) {
    return step(seed);
}
int main() {
    let work : Work = new Work();
    let x : long = 1;
    for (let i : int = 0; i < 20; i += 1) {
        x = imported(x) + work.method(x) + generic(x) + apply(x, long(seed : long) {
            let y : long = seed;
            for (let k : int = 0; k < 2000000; k += 1) {
                y = (y * (39 as long) + (k as long)) % (999961 as long);
            }
            return y;
        });
    }
    print(x as string);
    return 0;
}
SQT
cd elsewhere || exit 1
WORK_OUT="$WORK/.out"
profile "../klasör adı/ana program.sqt"
for name in imported Work.method "generic<long>" lambda; do
  at_least "names: $name" "$(part "$name")" 10
done
[[ "$out" == *"alt/araç.sqt:1"* && "$out" == *"ana program.sqt:4"* && "$out" == *"ana program.sqt:12"* ]]
check "names: short paths and lines, from another directory" $? "$out"
[[ "$out" != *"$WORK"* ]] || [[ "$out" != *"  functions"*"$WORK"* ]]
check "names: no absolute path among the functions" $? "$out"
cd "$WORK" || exit 1

# ---- little or no CPU time: no share is made up
printf 'int main() { return 0; }\n' > short.sqt
profile short.sqt --runs 300
[[ "$out" == *"too few samples"* && "$out" != *"%"* ]]
check "short program: says that there are too few samples" $? "$out"
check "short program: says how often it ran" "$([[ "$out" == *"samples from "*" runs"* ]]; echo $?)" "$out"
# as many sampled runs as asked for, not ten
[[ "$out" == *"ran 300 times: 10 timed, 290 sampled"* && "$out" == *"samples from 290 runs"* ]]
check "short program: the number of runs asked for" $? "$out"
printf 'import { sleep } from "thread";\nint main() { sleep(100); return 0; }\n' > sleeping.sqt
profile sleeping.sqt
[[ "$out" == *"too few samples"* && "$out" != *"%"* ]]
check "sleeping program: waiting is not CPU time" $? "$out"
cat > rough.sqt <<'SQT'
int main() {
    let x : long = 1;
    for (let i : int = 0; i < 2000000; i += 1) {
        x = (x * (31 as long) + (i as long)) % (1000003 as long);
    }
    print(x as string);
    return 0;
}
SQT
profile rough.sqt
[[ "$out" == *"samples: the percentages are rough"* ]]
check "a few milliseconds: the report says that it is rough" $? "$out"
# about 40 ms a run: enough only when the program is run several times
sed 's/2000000/12000000/' rough.sqt > repeated.sqt
profile repeated.sqt
[[ "$out" == *"where the time goes"* && "$out" != *rough* ]]
check "a short program is run until there are enough samples" $? "$out"

# ---- what the OS thread of main does after the program is not the program's work
cat > exit.sqt <<'SQT'
int main() {
    let all : string[] = [];
    for (let i : int = 0; i < 40000; i += 1) {
        all.push(i.toString());
    }
    print(all.length);
    return 0;
}
SQT
profile exit.sqt --runs 210
[[ "$out" == *"program start and exit "*"% of all samples, not counted below"* ]]
check "program start and exit: a line of their own" $? "$out"
[ "$(sum)" = 100 ]
check "program start and exit: the shares of the rest add up to 100" $? "$out"

# ---- a run of less than a millisecond of processor time is sampled too
cp "$ROOT/examples/table.sqt" brief.sqt
profile brief.sqt --runs 900
[[ "$out" == *"where the time goes"* && "$out" == *"program start and exit "* &&
  "$out" == *"functions, of your code"* && "$out" == *printTable* ]]
check "a brief run: its shares are given" $? "$out"

# ---- the program runs as often as asked, no more: each run leaves a line in a file
cat > counted.sqt <<'SQT'
import { appendFile } from "fs";
int main() {
    appendFile("ran.txt", "x\n" as byte[]) catch e {
        return 9;
    };
    return 0;
}
SQT
ran() { # arguments of bench, the number of lines wanted
  rm -f ran.txt
  run bench counted.sqt $1
  [ "$code" = 0 ] && [ "$(wc -l <ran.txt)" = "$2" ]
  check "bench $1: the program runs $2 times" $? "exit $code, $(wc -l <ran.txt) lines: $out$err"
}
for n in 1 3 10; do
  ran "--runs $n" $n
  ran "--profile --runs $n" $n
done
ran "--runs 30" 30
ran "" 10
ran "--profile" 20
run bench counted.sqt --profile --runs 1
[[ "$out" == *"1 run at -O3, measured with the profiler"* && "$out" == *"ran 1 time,"* ]]
check "one profiled run: its time is the measured one" $? "$out"
sed 's/return 0;$/let a : int[] = [1];\n    return a[4];/' counted.sqt >stops.sqt
for flags in "--runs 10" "--profile --runs 10" "--profile --runs 1"; do
  rm -f ran.txt
  run bench stops.sqt $flags
  [ "$code" = 101 ] && [ "$(wc -l <ran.txt)" = 1 ]
  check "bench $flags: a panic ends it after the first run" $? "exit $code: $out$err"
done
for value in 0 -1 x 100001 99999999999999999999 1.5 ""; do
  rm -f ran.txt
  run bench counted.sqt --runs "$value"
  [ "$code" = 2 ] && [ "$err" != "" ] && [ ! -e ran.txt ]
  check "--runs '$value' is refused and nothing runs" $? "exit $code: $err"
done
run run counted.sqt --runs 3
[ "$code" = 2 ] && [[ "$err" == *"--runs belongs to bench"* ]]
check "--runs belongs to bench" $? "exit $code: $err"

# ---- the list of functions stops at ten
{
  for i in $(seq 12); do
    printf 'long f%s(x : long) {\n    for (let i : int = 0; i < 3000000; i += 1) {\n        x = (x * (31 as long) + (i as long)) %% (1000003 as long);\n    }\n    return x;\n}\n' "$i"
  done
  echo 'int main() {'
  echo '    let x : long = 1;'
  for i in $(seq 12); do echo "    x = f$i(x);"; done
  echo '    print(x as string);'
  echo '    return 0;'
  echo '}'
} > many.sqt
profile many.sqt
[ "$(awk 'f && /many.sqt:/ { n++ } /^  functions/ { f = 1 } END { print n + 0 }' "$WORK/.out")" = 10 ]
check "ten functions at most" $? "$out"

# ---- deep recursion, near the end of the stack
cat > deep.sqt <<'SQT'
long down(depth : int, x : long) {
    if (depth == 0) {
        return x;
    }
    let y : long = down(depth - 1, (x * (31 as long) + (depth as long)) % (1000003 as long));
    return (y + x) % (999983 as long);
}
int main() {
    let x : long = 1;
    for (let i : int = 0; i < 1500; i += 1) {
        x = down(40000, x);
    }
    print(x as string);
    return 0;
}
SQT
profile deep.sqt
at_least "deep recursion: the function" "$(part down)" 80

# ---- a recursion inside the standard library: the function that asked for the sort is far up
cat > sorting.sqt <<'SQT'
void sorting(items : int[]) {
    items.sort();
}
int main() {
    let items : int[] = [];
    let seed : long = 1;
    for (let i : int = 0; i < 1000000; i += 1) {
        seed = (seed * (48271 as long)) % (2147483647 as long);
        items.push(seed as int);
    }
    sorting(items);
    print(items[0] as string);
    return 0;
}
SQT
profile sorting.sqt
at_least "deep library recursion: the caller" "$(part sorting)" 70

# ---- threads: every OS thread is sampled. `main` keeps its worker (no preemption), so what the
# other workers do is only seen when they are sampled too.
for workers in 4 8; do
  cat > "threads$workers.sqt" <<SQT
import { setMaxRunning, setPreemption } from "thread";
long spread(seed : long) {
    let x : long = seed;
    for (let i : int = 0; i < 60000000; i += 1) {
        x = (x * (31 as long) + (i as long)) % (1000003 as long);
    }
    return x;
}
void worker(seed : long, done : channel<long>) {
    done.send(spread(seed));
}
int main() {
    setMaxRunning($workers);
    setPreemption(false);
    let done : channel<long> = channel<long>(16);
    for (let i : int = 1; i < $workers; i += 1) {
        spawn worker(i as long, done);
    }
    let x : long = 1;
    for (let i : int = 0; i < 60000000; i += 1) {
        x = (x * (37 as long) + (i as long)) % (999983 as long);
    }
    for (let i : int = 1; i < $workers; i += 1) {
        x += done.receive() ?? 0;
    }
    print(x as string);
    return 0;
}
SQT
  SAQUT_WORKERS=$workers profile "threads$workers.sqt"
  if [ "$(nproc)" -ge 2 ]; then
    at_least "$workers workers: the other threads are sampled" "$(part spread)" 45
  fi
done

# ---- signals of the program, the one the sampler uses among them
cat > signals.sqt <<'SQT'
import { signals, exec, pid, ExecResult } from "process";
long spin(x : long) {
    for (let i : int = 0; i < 40000000; i += 1) {
        x = (x * (31 as long) + (i as long)) % (1000003 as long);
    }
    return x;
}
int main(){
    let ch : channel<int> = signals([10, 62]) catch e {
        return 2;
    };
    let x : long = spin(1);
    let first : ExecResult = exec("kill", ["-s", "10", pid() as string]) catch e {
        return 3;
    };
    if ((ch.receive() ?? 0) != 10) {
        return 4;
    }
    let second : ExecResult = exec("kill", ["-s", "62", pid() as string]) catch e {
        return 5;
    };
    if ((ch.receive() ?? 0) != 62) {
        return 6;
    }
    ch.close();
    x = spin(x);
    print(x as string);
    return 0;
}
SQT
profile signals.sqt
at_least "signals: sampling goes on" "$(part spin)" 60

# ---- how a program ends
cat > exits.sqt <<'SQT'
import { exit } from "process";
long spin(x : long) {
    for (let i : int = 0; i < 100000000; i += 1) {
        x = (x * (31 as long) + (i as long)) % (1000003 as long);
    }
    return x;
}
int main() {
    print(spin(1) as string);
    exit(0);
    return 1;
}
SQT
profile exits.sqt
at_least "exit(): the samples are there" "$(part spin)" 90
printf 'int main() { let a : int = 0; return 1 / a; }\n' > crash.sqt
run bench crash.sqt --profile
[ "$code" = 101 ] && [[ "$err" == *"panic: division by zero"*"nothing is measured"* && -z "$out" ]]
check "a panic is reported as without --profile" $? "$code $out $err"

# ---- a child process is not sampled and is waited for as ever
cat > child.sqt <<'SQT'
import { exec, ExecResult } from "process";
int main() {
    let r : ExecResult = exec("sh", ["-c", "i=0; while [ $i -lt 100000 ]; do i=$((i+1)); done; exit 7"]) catch e {
        return 2;
    };
    if (r.code != 7) {
        return 3;
    }
    return 0;
}
SQT
profile child.sqt
[[ "$out" == *"too few samples"* ]]
check "child: its CPU time is not the program's" $? "$out"

# ---- reading files and stdin while being sampled: no interrupted call shows
head -c 3000000 /dev/zero | tr '\0' 'a' > data.txt
cat > reading.sqt <<'SQT'
import { readFile } from "fs";
import { readAll } from "stdin";
int main() {
    let rest : string = readAll() catch e {
        return 2;
    };
    let total : long = 0;
    for (let i : int = 0; i < 300; i += 1) {
        let text : byte[] = readFile("data.txt") catch e {
            return 3;
        };
        total += text.length as long;
    }
    if (total != (900000000 as long)) {
        return 4;
    }
    return 0;
}
SQT
profile reading.sqt
[ -z "$err" ]
check "reading: nothing on stderr" $? "$err"

# ---- the command line
run run short.sqt --profile
[ "$code" = 2 ] && [[ "$err" == *"--profile belongs to bench"* ]]
check "--profile with run" $? "$code $err"
run build short.sqt -o short --profile
[ "$code" = 2 ] && [ ! -e short ]
check "--profile with build" $? "$code $err"
run --help
[[ "$out" == *"--profile"* ]]
check "help names --profile" $? "$out"
run bench short.sqt
[[ "$out" != *compile* && "$out" != *"where the time"* ]]
check "bench without --profile is as before" $? "$out"
# an ordinary build holds nothing of the sampler
run build short.sqt -o short
[ "$code" = 0 ] && ! grep -aq "__wrap_pthread_create\|rt_profile_start" short
check "build: no sampler in the executable" $? "$code $err"

# ---- every name of the table exists
library=$(dirname "$SAQUT")/libsaqutrt-profile.a
[ -f "$library" ] || library=$(dirname "$SAQUT")/../lib/saqut/libsaqutrt-profile.a
libgcc=$(dirname "$library")/kit/libgcc.a
# a sanitizer build has no kit: it links with the system compiler, so with that one's libgcc
[ -f "$libgcc" ] || libgcc=$(c++ -print-libgcc-file-name)
nm -C "$library" "$libgcc" 2>/dev/null | sed 's/(anonymous namespace):://g' > symbols.txt
table=$ROOT/src/profile/Categories.def
for name in $(sed -n 's/^SAQUT_PROFILE_RUNTIME([A-Za-z]*, "\([^"]*\)")$/\1/p' "$table"); do
  # GCC may keep only a part of a function, under a C name like "allocString.part.0"
  grep -qE " [tTwW] $name(\(|$| |\.(part|isra|constprop|cold))" symbols.txt
  check "table: the runtime has $name" $? "no such symbol"
done
# a function that may be inlined away altogether: a symbol, or else its definition in the sources
for name in $(sed -n 's/^SAQUT_PROFILE_INLINABLE([A-Za-z]*, "\([^"]*\)")$/\1/p' "$table"); do
  grep -qE " [tTwW] $name(\(|$| |\.(part|isra|constprop|cold))" symbols.txt ||
    grep -qE "^[A-Za-z].*[ *&]${name##*::}\(" "$ROOT"/src/runtime/*.cpp
  check "table: the runtime has $name" $? "no such symbol and no such definition"
done
for name in $(sed -n 's/^SAQUT_PROFILE_STANDARD([A-Za-z]*, "\([^"]*\)")$/\1/p' "$table"); do
  plain=${name%<>}
  [ "$plain" != "$name" ] && pattern="\\b$plain<" || pattern="\\b$plain\\("
  grep -qE "^[A-Za-z].*$pattern" "$ROOT"/std/*.sqt
  check "table: the standard library has $name" $? "no such function"
done

echo "profile: $checks checks, $failures failed"
[ "$failures" = 0 ]
