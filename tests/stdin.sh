#!/bin/bash
# `std/stdin.sqt` (DECISIONS.md K-132, K-139): what reaches the program over a real descriptor
# (pipe, file, /dev/null, closed, terminal-like pieces), with 1 and 4 workers.
# usage: tests/stdin.sh <path-to-saqut>
SAQUT=${1:-build/saqut}
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
failed=()
checks=0
# every failed check is also kept beside the binary: a run whose output was lost still tells which
log="$(dirname "$SAQUT")/stdin-failures.log"
check() { # name, expected, got
  checks=$((checks + 1))
  if [ "$2" != "$3" ]; then
    local line
    line="[FAIL] stdin: $1: expected $(printf %q "${2:0:200}"), got $(printf %q "${3:0:200}")"
    echo "  $line"
    echo "$(date -u +%FT%TZ) $line" >>"$log"
    failed+=("$1")
  fi
}

cat >"$WORK/lines.sqt" <<'SQT'
import { readLine } from "stdin";
int main() {
    let count : int = 0;
    while (true) {
        let next : opt<string> = readLine() catch e {
            print(e.message);
            return 3;
        };
        let line : string = next else {
            break;
        };
        count += 1;
        print("<" + line + "> " + (line.byteLength as string));
    }
    print("lines " + (count as string));
    let after : opt<string> = readLine() catch e {
        return 4;
    };
    print(after ?? "still ended");
    return 0;
}
SQT

cat >"$WORK/long.sqt" <<'SQT'
import { readLine } from "stdin";
int main() {
    let next : opt<string> = readLine() catch e {
        return 3;
    };
    let line : string = next ?? "";
    print(line.byteLength);
    return 0;
}
SQT

cat >"$WORK/all.sqt" <<'SQT'
import { readLine, readAll } from "stdin";
int main() {
    let first : opt<string> = readLine() catch e {
        return 3;
    };
    print(first ?? "none");
    let rest : string = readAll() catch e {
        return 3;
    };
    print("rest " + (rest.byteLength as string));
    let again : string = readAll() catch e {
        return 3;
    };
    print("again " + (again.byteLength as string));
    return 0;
}
SQT

cat >"$WORK/bytes.sqt" <<'SQT'
import { readBytes } from "stdin";
import { decode } from "utf8";
int main() {
    let data : byte[] = readBytes() catch e {
        print(e.message);
        return 3;
    };
    print(data.length);
    let text : string = decode(data) catch e {
        print(e.message);
        return 0;
    };
    print(text);
    return 0;
}
SQT

# Threads read the same input at once while another one goes on computing; every line arrives
# whole exactly once.
cat >"$WORK/threads.sqt" <<'SQT'
import { readLine } from "stdin";
import { sleep } from "thread";
void reader(done : channel<long>) {
    let sum : long = 0;
    while (true) {
        let next : opt<string> = readLine() catch e {
            break;
        };
        let line : string = next else {
            break;
        };
        sum += long.parse(line) catch e {
            yield -1000000000;
        };
    }
    done.send(sum);
}
void ticker(done : channel<int>) {
    sleep(10);
    print("tick");
    done.send(1);
}
int main() {
    let done : channel<long> = channel<long>(4);
    let ticked : channel<int> = channel<int>(1);
    for (let i : int = 0; i < 4; i += 1) {
        spawn reader(done);
    }
    spawn ticker(ticked);
    print(ticked.receive() ?? 0);
    let sum : long = 0;
    for (let i : int = 0; i < 4; i += 1) {
        sum += done.receive() ?? 0;
    }
    print(sum as string);
    return 0;
}
SQT

# A thread waits for input, its callback group dies by a panic: nothing waits any more, so the
# deadlock that follows is seen and the input is left for others.
cat >"$WORK/dead.sqt" <<'SQT'
import { readLine } from "stdin";
import { sleep } from "thread";
void owner(input : channel<int>, ready : channel<int>) {
    let zero : int = 0;
    input.onMessage(void(v : int) {
        print((v / zero) as string);
    });
    ready.send(1);
    let next : opt<string> = readLine() catch e {
        return;
    };
}
int main() {
    let input : channel<int> = channel<int>(1);
    let ready : channel<int> = channel<int>(1);
    spawn owner(input, ready);
    let started : int = ready.receive() ?? 0;
    sleep(20);
    input.send(started);
    sleep(100);
    let next : opt<string> = readLine() catch e {
        return 3;
    };
    print(next ?? "none");
    return 0;
}
SQT

# `read` (some bytes), and what "terminal" says without a terminal
cat >"$WORK/some.sqt" <<'SQT'
import { read, readLine } from "stdin";
import { setRaw, size, Size } from "terminal";
int main() {
    let total : int = 0;
    let first : opt<string> = readLine() catch e {
        print(e.message);
        return 3;
    };
    print(first ?? "none");
    while (true) {
        let part : byte[] = read(4) catch e {
            print(e.message);
            return 3;
        };
        if (part.length == 0) {
            break;
        }
        if (part.length > 4) {
            return 4;
        }
        total += part.length;
    }
    print(total);
    let ended : byte[] = read(4) catch e {
        return 5;
    };
    print(ended.length);
    let _none : byte[] = read(-1) catch e {
        print(e.message);
        yield [];
    };
    setRaw(false) catch e {
        print(e.message);
    };
    setRaw(true) catch e {
        print(e.message);
    };
    let _screen : Size = size() catch e {
        print(e.message);
        return 0;
    };
    return 6;
}
SQT
tail_of_some=$'read: `max` must be at least 1\nsetRaw: standard input is not a terminal\nsize: standard output, input and error are not terminals'

for workers in 1 4; do
  export SAQUT_WORKERS=$workers
  run() { timeout 120 "$SAQUT" run "$WORK/$1.sqt"; }
  w="[$workers]"

  got=$(printf 'a\nbb\r\n\nlast' | run lines 2>&1); code=$?
  check "lines $w" $'<a> 1\n<bb\r> 3\n<> 0\n<last> 4\nlines 4\nstill ended' "$got"
  check "lines code $w" 0 "$code"
  # --debug: the leak counter is checked at the end
  got=$(printf 'a\nbb\n' | timeout 120 "$SAQUT" run --debug "$WORK/lines.sqt" 2>/dev/null); code=$?
  check "no leak $w" $'<a> 1\n<bb> 2\nlines 2\nstill ended' "$got"
  check "no leak code $w" 0 "$code"
  got=$(printf '' | run lines 2>&1)
  check "empty input $w" $'lines 0\nstill ended' "$got"
  got=$(run lines </dev/null 2>&1)
  check "no input (/dev/null) $w" $'lines 0\nstill ended' "$got"
  printf 'x\ny\n' >"$WORK/input"
  got=$(run lines <"$WORK/input" 2>&1)
  check "file $w" $'<x> 1\n<y> 1\nlines 2\nstill ended' "$got"
  got=$(run lines <&- 2>&1); code=$?
  check "closed $w" 'readLine: Bad file descriptor' "$got"
  check "closed code $w" 3 "$code"
  # pieces arrive one after another; the pipe closes in the middle of a line
  got=$( (printf 'he'; sleep 0.2; printf 'llo\nwor'; sleep 0.2; printf 'ld') | run lines 2>&1)
  check "pieces $w" $'<hello> 5\n<world> 5\nlines 2\nstill ended' "$got"

  got=$(printf 'first\nabcdefghij' | run some 2>&1); code=$?
  check "read from a pipe $w" $'first\n10\n0\n'"$tail_of_some" "$got"
  check "read code $w" 0 "$code"
  got=$(run some </dev/null 2>&1)
  check "read of /dev/null $w" $'none\n0\n0\n'"$tail_of_some" "$got"
  printf 'f\nxy' >"$WORK/input"
  got=$(run some <"$WORK/input" 2>&1)
  check "read of a file $w" $'f\n2\n0\n'"$tail_of_some" "$got"
  got=$(run some <&- 2>&1)
  check "read of a closed input $w" 'readLine: Bad file descriptor' "$got"

  head -c 3000000 /dev/zero | tr '\0' a >"$WORK/big"
  got=$(cat "$WORK/big" | run long 2>&1)
  check "long line from a pipe $w" 3000000 "$got"
  got=$(run long <"$WORK/big" 2>&1)
  check "long line from a file $w" 3000000 "$got"

  got=$(printf 'first\nsecond\nthird' | run all 2>&1)
  check "readAll after readLine $w" $'first\nrest 12\nagain 0' "$got"
  got=$(run all <"$WORK/big" 2>&1 | tail -2)
  check "readAll of nothing left $w" $'rest 0\nagain 0' "$got"
  got=$( (printf 'a\n'; sleep 0.2; cat "$WORK/big") | run all 2>&1)
  check "readAll in pieces $w" $'a\nrest 3000000\nagain 0' "$got"

  got=$(printf 'ok \xc3\xa9' | run bytes 2>&1)
  check "bytes $w" $'5\nok é' "$got"
  got=$(printf 'ab\xff\x00z' | run bytes 2>&1)
  check "bytes that are not UTF-8 $w" $'5\ninvalid UTF-8 at byte 2' "$got"

  seq 1 20000 >"$WORK/numbers"
  got=$( (sleep 0.3; cat "$WORK/numbers") | run threads 2>&1)
  check "threads on a pipe $w" $'tick\n1\n200010000' "$got"
  got=$(run threads <"$WORK/numbers" 2>&1)
  check "threads on a file $w" $'tick\n1\n200010000' "$(printf '%s' "$got")"
  # line by line, so that several readers wait at once
  got=$(for i in $(seq 1 40); do echo "$i"; sleep 0.01; done | run threads 2>&1)
  check "threads, one line at a time $w" $'tick\n1\n820' "$got"

  got=$( (sleep 2; echo left) | run dead 2>/dev/null); code=$?
  check "dead reader $w" left "$got"
  check "dead reader code $w" 0 "$code"
  # waiting for input is not a deadlock
  got=$( (sleep 1; echo late) | run long 2>&1)
  check "slow writer $w" 4 "$got"
done

if [ ${#failed[@]} != 0 ]; then
  echo "stdin tests: ${#failed[@]} of $checks failed (kept in $log):"
  printf '  %s\n' "${failed[@]}"
  exit 1
fi
echo "stdin tests: $checks checks passed"
