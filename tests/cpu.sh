#!/bin/bash
# `saqut build --cpu` (DECISIONS.md K-167): every target is built, its executables run on the
# processor it names and, one step below, stop with the start-up message. The other processors are
# QEMU's (user mode). Without qemu-x86_64 only what this computer can show is checked, and the
# script ends with 77 (skipped), never with success.   usage: tests/cpu.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
TESTS=$(cd "$(dirname "$0")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
failures=0
checks=0
fail() { echo "  [FAIL] cpu: $*"; failures=$((failures + 1)); }
pass() { checks=$((checks + 1)); }
if [ "$(uname -m)" != x86_64 ]; then echo "cpu: not an x86-64 computer, nothing tested"; exit 77; fi
QEMU=$(command -v qemu-x86_64)
# a sanitizer build links its executables with the sanitizer, which does not start under QEMU
if grep -qa -e __asan_init -e __tsan_init "$SAQUT"; then echo "cpu: sanitizer build, nothing tested"; exit 77; fi

# ---- the programs: each prints something that depends on what it computed
cat > doubles.sqt <<'SQT'
int main() {
    let a : double[] = [];
    for (let i : int = 0; i < 1000; i += 1) { a.push(i as double); }
    let s : double = 0.0;
    for (let k : int = 0; k < 50; k += 1) {
        for (let i : int = 0; i < a.length; i += 1) { a[i] = a[i] * 1.001 + 1.0; }
    }
    for (const x : double in a) { s += x; }
    print(s);
    return 3;
}
SQT
cat > text.sqt <<'SQT'
int main() {
    let line : string = "";
    for (let i : int = 0; i < 200; i += 1) { line += "ağaç " + i.toString() + ","; }
    const parts : string[] = line.split(",");
    print(parts.length);
    print(line.toUpper().indexOf("AĞAÇ 199"));
    print(line.replace("ağaç", "oak").length);
    return 0;
}
SQT
programs="$WORK/doubles.sqt $WORK/text.sqt $TESTS/sqt/decimal_arithmetic.sqt $TESTS/sqt/fs_file.sqt \
$TESTS/sqt/thread_01_hello_spawn.sqt $TESTS/../examples/threads.sqt $TESTS/sqt/net_basic.sqt"

# runs a program in an empty directory: $code and $out; QEMU's warnings are not the program's
execute() { # qemu processor or "host", executable
  rm -rf "$WORK/.run" && mkdir "$WORK/.run"
  local runner=()
  [ "$1" = host ] || runner=("$QEMU" -cpu "$1")
  (cd "$WORK/.run" && timeout 120 "${runner[@]}" "$2" >"$WORK/.out" 2>"$WORK/.err" </dev/null)
  code=$?
  out=$(cat "$WORK/.out")
  err=$(grep -v '^qemu-x86_64: warning:' "$WORK/.err")
}

# instructions that plain x86-64 does not have, in an object file
beyond_v1() {
  objdump -d --no-show-raw-insn "$1" |
    grep -cE '^ *[0-9a-f]+:\s+(v[a-z0-9]+|popcnt|lzcnt|tzcnt|shlx|shrx|sarx|mulx|movbe|pshufb|pmulld|roundsd|ptest|crc32)\b'
}

# ---- what every program prints and returns, taken from `run`
declare -A wanted_out wanted_code
for source in $programs; do
  [ -f "$source" ] || { fail "no program $source"; continue; }
  name=$(basename "$source" .sqt)
  rm -rf .run && mkdir .run
  wanted_out[$name]=$(cd .run && "$SAQUT" run "$source" 2>/dev/null)
  wanted_code[$name]=$?
done

# ---- build every program for every target
targets="default v1 v2 v3 v4 native skylake znver3"
for target in $targets; do
  flag=(--cpu "$target")
  [ "$target" = default ] && flag=()
  for source in $programs; do
    name=$(basename "$source" .sqt)
    if SAQUT_KEEP_OBJ=1 "$SAQUT" build "$source" -o "$target-$name" "${flag[@]}" 2>.err; then
      pass
    else
      fail "build $name for $target: $(cat .err)"
    fi
  done
done

for target in default v1; do
  for source in $programs; do
    name=$(basename "$source" .sqt)
    count=$(beyond_v1 "$target-$name.o")
    [ "$count" = 0 ] && pass || fail "$target $name has $count instructions beyond x86-64"
  done
done
# the loop over doubles is vectorized: a wider target must show it, or --cpu does nothing
[ "$(objdump -d v3-doubles.o | grep -c ymm)" != 0 ] && pass || fail "v3 has no ymm register"

runs() { # target, qemu processor or "host"
  for source in $programs; do
    name=$(basename "$source" .sqt)
    execute "$2" "$WORK/$1-$name"
    if [ "$code" = "${wanted_code[$name]}" ] && [ "$out" = "${wanted_out[$name]}" ]; then
      pass
    else
      fail "$1 $name on $2: exit $code (wanted ${wanted_code[$name]}), ${out:0:200} $err"
    fi
  done
}

stops() { # target, qemu processor or "host", text of the message
  for source in $programs; do
    name=$(basename "$source" .sqt)
    execute "$2" "$WORK/$1-$name"
    if [ "$code" = 102 ] && [ -z "$out" ] && [[ "$err" == "this program needs "*"$3"*"--cpu v1" ]] &&
      [ "$(wc -l <<<"$err")" = 1 ]; then
      pass
    else
      fail "$1 $name on $2 should stop: exit $code, out '${out:0:100}', err '${err:0:300}'"
    fi
  done
}

host_has_avx512() {
  local flags feature
  flags=" $(grep -m1 '^flags' /proc/cpuinfo) "
  for feature in avx512f avx512bw avx512cd avx512dq avx512vl; do
    [[ "$flags" == *" $feature "* ]] || return 1
  done
}

# ---- on this computer
runs default host
runs v1 host
runs native host
if host_has_avx512; then
  runs v4 host
  echo "cpu: v4 ran on this computer's AVX-512"
else
  stops v4 host "avx512f"
  echo "cpu: v4 not tested here (no AVX-512): only its start-up message"
fi

if [ -z "$QEMU" ]; then
  echo "cpu: $checks checks, $failures failures"
  echo "cpu: qemu-x86_64 is not installed, OTHER PROCESSORS WERE NOT TESTED"
  [ "$failures" = 0 ] && exit 77
  exit 1
fi

# ---- on QEMU's processors: every target on its own and one below
for processor in qemu64 core2duo phenom Nehalem; do
  runs default "$processor"
done
runs v1 qemu64
runs v2 Nehalem
stops v2 core2duo "x86-64-v2"
runs v3 Haswell
stops v3 Nehalem "avx2"
stops v4 Haswell "avx512f"
runs skylake Skylake-Client
stops skylake Nehalem "avx2"
runs znver3 EPYC-Milan
stops znver3 Haswell "(missing: sse4a)"
stops znver3 Nehalem "avx2"
stops native qemu64 "a processor like the one it was built on"

echo "cpu: $checks checks, $failures failures"
[ "$failures" = 0 ]
