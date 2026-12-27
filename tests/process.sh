#!/usr/bin/env bash
# What of "process" needs a look from outside (DECISIONS.md K-139): a child outlives the program,
# it starts with default signals, and signals that nobody listens to keep their meaning.
# Stops only processes started here, by their number.
# usage: tests/process.sh <saqut>
set -u
saqut=$(realpath "$1")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work" || exit 1
failures=()
log="$(dirname "$saqut")/process-failures.log"

check() { # name, expected, got
    if [ "$2" != "$3" ]; then
        failures+=("$1: expected [$2], got [$3]")
    fi
}

# the program ends, the child goes on
cat > survive.sqt <<'SQT'
import { startProcess, Process } from "process";
int main() {
    let args : string[] = ["-c", "echo $$ > pid; exec sleep 20"];
    let p : Process = startProcess("sh", args) catch e {
        print(e.message);
        return 1;
    };
    for (const part : byte[] in p.output) {
    }
    return 0;
}
SQT
# (the program must not wait for the output: the loop goes)
sed -i '/for (const part/,+1d' survive.sqt
timeout 10 "$saqut" run survive.sqt >out 2>&1
check "survive: exit" 0 $?
for _ in $(seq 100); do
    [ -s pid ] && break
    sleep 0.05
done
child=$(cat pid 2>/dev/null)
if [ -n "$child" ] && kill -0 "$child" 2>/dev/null; then
    check "survive: child alive" sleep "$(cat "/proc/$child/comm")"
    kill "$child"
else
    failures+=("survive: the child is gone")
fi

# the child starts with no blocked signals and SIGPIPE not ignored, whatever we got
cat > masks.sqt <<'SQT'
import { exec, ExecResult } from "process";
import { decode } from "utf8";
int main() {
    let r : ExecResult = exec("sed", ["-n", "s/^Sig\\(Blk\\|Ign\\):\\t/\\1 /p", "/proc/self/status"]) catch e {
        print(e.message);
        return 1;
    };
    print(decode(r.output) catch e {
        yield e.message;
    });
    return 0;
}
SQT
got=$( (trap '' PIPE; timeout 10 "$saqut" run masks.sqt) 2>&1)
blocked=$(printf '%s\n' "$got" | sed -n 's/^Blk //p')
ignored=$(printf '%s\n' "$got" | sed -n 's/^Ign //p')
check "masks: blocked" 0000000000000000 "$blocked"
check "masks: SIGPIPE ignored" 0 $(((0x${ignored:-1000} >> 12) & 1))

# closed standard streams: the pipes must not land on 0, 1 or 2
cat > closed.sqt <<'SQT'
import { exec, exit, ExecResult } from "process";
int main() {
    let r : ExecResult = exec("sh", ["-c", "cat; echo out; echo err >&2"]) catch e {
        return 1;
    };
    if (r.output.length == 4 && r.errorOutput.length == 4) {
        return 0;
    }
    return 2;
}
SQT
timeout 10 "$saqut" run closed.sqt <&- >&- 2>&-
check "closed streams" 0 $?

# after the last channel is closed the signal ends the program again
cat > restored.sqt <<'SQT'
import { signals, exec, pid, ExecResult } from "process";
import { sleep } from "thread";
int main() {
    let ch : channel<int> = signals([2]) catch e {
        return 1;
    };
    ch.close();
    let r : ExecResult = exec("kill", ["-s", "INT", pid() as string]) catch e {
        return 1;
    };
    sleep(2000);
    return 0;
}
SQT
# (a script's background jobs ignore SIGINT: the foreground keeps the default)
timeout --foreground 10 "$saqut" run restored.sqt >out 2>&1
check "restored: killed by SIGINT" 130 $?

# main has returned and a thread listens: Ctrl+C still arrives in its channel
cat > listener.sqt <<'SQT'
import { signals, exec, pid, ExecResult } from "process";
import { sleep } from "thread";
void listen(ch : channel<int>) {
    print("got " + (ch.receive() ?? -1) as string);
}
void send() {
    sleep(200);
    let _r : ExecResult = exec("kill", ["-s", "INT", pid() as string]) catch e {
        return;
    };
}
int main() {
    let ch : channel<int> = signals([2]) catch e {
        return 1;
    };
    spawn listen(ch);
    spawn send();
    return 0;
}
SQT
got=$(timeout --foreground 10 "$saqut" run listener.sqt 2>&1)
check "listener after main: exit" 0 $?
check "listener after main" "got 2" "$got"

if [ ${#failures[@]} -ne 0 ]; then
    printf '[FAIL] process: %s\n' "${failures[@]}" | tee -a "$log"
    exit 1
fi
echo "process: all checks passed"
