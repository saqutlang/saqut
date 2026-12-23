---
title: "process"
description: "The running program itself, other programs and signals."
---

A **process** is a running program. The `process` module works with your own and starts others.

## Your own program

- `void exit(code : int)`<br />ends the program now with this code
- `int pid()`<br />process number
- `Result<string> cwd()`<br />current directory
- `Result<void> chdir(path : string)`<br />changes it, for every thread of the program

`cwd` and `chdir` fail when the directory cannot be read or entered.

```saqut title="basic.sqt"
import { pid, cwd, chdir } from "process";
import { mkdir } from "fs";
import { basename } from "path";

Result<void> work() {
    print((pid() > 0).toString());
    mkdir("demo")?;
    chdir("demo")?;
    print(basename(cwd()?));
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
true
demo
```

`exit` writes out what was printed and ends at once; it does not wait for other threads.

```saqut title="leave.sqt" exit=3
import { exit } from "process";

int main() {
    print("before");
    exit(3);
    print("after");
    return 0;
}
```

```text output
before
```

## Running another program

- `Result<ExecResult> exec(program : string, args : string[])`
- `Result<ExecResult> exec(program : string, args : string[], input : byte[])`
- `struct ExecResult { code : int; output : byte[]; errorOutput : byte[]; }`

`exec` looks the program up in `PATH` and waits until it ends.

- It does **not** start a shell. Each argument arrives exactly as written, so a space, `*` or `;` cannot turn into a command.
- An exit code other than 0 is **not** an error; read it from `code`. When a signal ended the program, `code` is 128 plus the signal number.
- The result is an error only when the program cannot be run.
- Without `input`, the other program reads `/dev/null`: it finds the input already at its end.

```saqut title="exec.sqt"
import { exec, ExecResult } from "process";
import { encode } from "utf8";

Result<void> work() {
    let hello : ExecResult = exec("echo", ["a b", "; ls", "*"])?;
    print((hello.output as string).trim());

    let failed : ExecResult = exec("sh", ["-c", "echo problem >&2; exit 3"])?;
    print(failed.code);
    print((failed.errorOutput as string).trim());

    let none : string[] = [];
    let sorted : ExecResult = exec("sort", none, encode("pear\napple\n"))?;
    print((sorted.output as string).trim());

    exec("no-such-program", none)?;
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
a b ; ls *
3
problem
apple
pear
exec "no-such-program": No such file or directory
```

## Reading output while it runs

- `Result<Process> startProcess(program : string, args : string[])`

It returns while the other program is still running. A `Process` has:

| Member | What it is |
|---|---|
| `output`, `errorOutput` | `channel<byte[]>`: what the program writes |
| `input.write(data)` | sends bytes to its input; `Result<void>` |
| `input.close()` | ends its input |
| `wait()` | `Result<int>`: the exit code; 128 plus the signal number if a signal ended it |
| `kill()` | ends it for certain (`SIGKILL`) |

The input is a `ProcessInput`, the type to write when you pass it to a function:

- `struct ProcessInput`

What to know:

- The output arrives in **pieces**, not in lines. A piece can hold several lines or half of one, so join the pieces before splitting into lines.
- Call `input.close()` when you have written everything. A program such as `sort` waits for the end of its input.
- If you do not read the output, the other program waits; memory does not grow.

```saqut title="stream.sqt"
import { startProcess, Process } from "process";
import { encode } from "utf8";

Result<void> work() {
    let none : string[] = [];
    let sorter : Process = startProcess("sort", none)?;
    sorter.input.write(encode("pear\n"))?;
    sorter.input.write(encode("apple\n"))?;
    sorter.input.close();

    let text : string = "";
    for (const part : byte[] in sorter.output) {
        text = text + (part as string);
    }
    print(text.trim());
    print(sorter.wait()?);
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
apple
pear
0
```

A started program keeps running after yours ends. Call `kill` if you want it stopped.

```saqut title="stop.sqt"
import { startProcess, Process } from "process";

Result<void> work() {
    let sleeper : Process = startProcess("sleep", ["30"])?;
    sleeper.kill();
    print(sleeper.wait()?);
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
137
```

## Signals

- `Result<channel<int>> signals(numbers : int[])`

A **signal** is a message from the operating system, such as the one sent by `Ctrl+C` (number 2). After `signals([2])`, `Ctrl+C` no longer ends the program: the number 2 arrives on the channel, until the channel is closed.

```saqut title="signal.sqt"
import { signals, exec, pid, ExecResult } from "process";

Result<void> work() {
    let interrupts : channel<int> = signals([2])?;

    // Here the program sends the signal to itself; Ctrl+C sends the same one.
    let sent : ExecResult = exec("kill", ["-s", "INT", pid() as string])?;

    print(interrupts.receive() ?? -1);
    interrupts.close();
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
2
```

To try it with the keyboard, delete the `exec` line, run the program and press `Ctrl+C`.
