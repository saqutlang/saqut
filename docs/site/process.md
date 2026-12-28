---
title: "process"
description: "The running program itself, other programs and signals."
tableOfContents:
  maxHeadingLevel: 4
---

A **process** is a running program. The `process` module works with your own and starts others.

## Quick answers

| I want to… | Use |
|---|---|
| run another program and get its output | [`exec`](/process/#exec) |
| read its output while it runs | [`startProcess`](/process/#startprocess) |
| end my program with an exit code | [`exit`](/process/#exit) |
| react to Ctrl+C | [`signals`](/process/#signals) |
| stop another process | [`sendSignal`](/process/#sendsignal) |

## Running another program

In the reference: [`exec`](/process/#exec), [`ExecResult`](/process/#execresult).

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

## Reference

Every name the `process` module exports. Methods need no import.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### exec

```saqut signature
Result<ExecResult> exec(
    program : string,
    args : string[]
)
Result<ExecResult> exec(
    program : string,
    args : string[],
    input : byte[]
)
Result<ExecResult> exec(
    program : string,
    args : string[],
    options : ProcessOptions
)
Result<ExecResult> exec(
    program : string,
    args : string[],
    input : byte[],
    options : ProcessOptions
)
```

Runs a program and waits until it ends. The name is looked up in `PATH`. No shell is used: each argument arrives as written.

**Parameters**

- **program** (`string`): the name or path of the program
- **args** (`string[]`): its arguments
- **input** (`byte[]`): what it reads from standard input; without it the input is at its end
- **options** (`ProcessOptions`): directory, environment and time limit, see [`ProcessOptions`](/process/#processoptions)

**Returns**: an [`ExecResult`](/process/#execresult). An exit code other than 0 is not an error.

**Errors**

- The program cannot be run, or an option is not valid.
- The `timeout` passed; what the program had written is lost.

**Error type**: `TimedOut` when the `timeout` passed, `InvalidArgument` for a bad option; otherwise the system's reason.

### ExecResult

```saqut signature
struct ExecResult {
    code : int;
    output : byte[];
    errorOutput : byte[];
}
```

What a finished program gave, from [`exec`](/process/#exec).

**Fields**

- **code** (`int`): the exit code; 128 plus the signal number when a signal ended it
- **output** (`byte[]`): what it wrote to standard output
- **errorOutput** (`byte[]`): what it wrote to standard error

### ProcessOptions

```saqut signature
struct ProcessOptions {
    directory : opt<string>;
    environment : opt<EnvEntry[]>;
    timeout : opt<int>;
}
```

Options for [`exec`](/process/#exec) and [`startProcess`](/process/#startprocess). Every field may be left out.

**Fields**

- **directory** (`opt<string>`): the working directory of the started program only (default: yours)
- **environment** (`opt<EnvEntry[]>`): its whole environment, as `EnvEntry` values from [`sys`](/sys/) (default: yours)
- **timeout** (`opt<int>`): milliseconds, more than 0 (default: none). When they pass, the program and what it started are killed. Such a program does not get `Ctrl+C` from the terminal

### startProcess

```saqut signature
Result<Process> startProcess(
    program : string,
    args : string[]
)
Result<Process> startProcess(
    program : string,
    args : string[],
    options : ProcessOptions
)
```

Starts a program like [`exec`](/process/#exec) and returns while it runs. Both channels close when the program closes them. If you do not receive what it writes, it waits.

**Parameters**

- **program** (`string`): the name or path of the program
- **args** (`string[]`): its arguments
- **options** (`ProcessOptions`): directory, environment and time limit, see [`ProcessOptions`](/process/#processoptions)

**Returns**: a [`Process`](/process/#process).

**Errors**: The program cannot be run, or an option is not valid.

**Error type**: `InvalidArgument` for a bad option; otherwise the system's reason.

### Process

```saqut signature
struct Process {
    id : long;
    input : ProcessInput;
    output : channel<byte[]>;
    errorOutput : channel<byte[]>;
}
```

A program that is running, made by [`startProcess`](/process/#startprocess). It goes on living when your program ends.

**Fields**

- **id** (`long`): the number the library uses; do not change it
- **input** (`ProcessInput`): its standard input
- **output** (`channel<byte[]>`): what it writes to standard output, piece by piece
- **errorOutput** (`channel<byte[]>`): what it writes to standard error, piece by piece

#### Process.kill

```saqut signature
void kill()
```

Ends the program for certain (`SIGKILL`). Nothing happens when it has ended.

#### Process.wait

```saqut signature
Result<int> wait()
```

Waits until the program ends.

**Returns**: the exit code; 128 plus the signal number when a signal ended it.

**Errors**: The `timeout` of the options passed.

**Error type**: `TimedOut`.

#### Process.pid

```saqut signature
int pid()
```

Asks the number the system gave the program.

**Returns**: the number.

#### Process.isRunning

```saqut signature
bool isRunning()
```

Has the program not ended yet?

**Returns**: `true` or `false`.

#### Process.signal

```saqut signature
Result<void> signal(number : int)
```

Sends a signal to this program, not to what it started. Nothing happens when it has ended.

**Parameters**

- **number** (`int`): the signal, 1 to 64

**Errors**: The number is not from 1 to 64, or the system refuses.

**Error type**: `InvalidArgument` for a number outside 1 to 64; otherwise the system's reason.

### ProcessInput

```saqut signature
struct ProcessInput {
    id : long;
}
```

The standard input of a started program, the field `input` of a [`Process`](/process/#process).

**Fields**

- **id** (`long`): the number the library uses; do not change it

#### ProcessInput.write

```saqut signature
Result<void> write(data : byte[])
```

Sends bytes to the input of the program. It waits while the program does not read.

**Parameters**

- **data** (`byte[]`): the bytes

**Errors**: The input is closed, or the program no longer reads.

**Error type**: `Closed` when the input is closed or nobody reads; otherwise the system's reason.

#### ProcessInput.close

```saqut signature
void close()
```

Ends the input. A program such as `sort` waits for this.

### exit

```saqut signature
void exit(code : int)
```

Ends the program at once with this exit code. What was printed is written out; other threads are not waited for.

**Parameters**

- **code** (`int`): the exit code

### findProgram

```saqut signature
opt<string> findProgram(name : string)
```

Finds the program that `exec(name, ...)` would run.

**Parameters**

- **name** (`string`): a program name; a name with `/` is taken as it is

**Returns**: the path, or `null` when there is no such program that can be run.

### pid

```saqut signature
int pid()
```

Asks your own number.

**Returns**: the process number of this program.

### parentPid

```saqut signature
int parentPid()
```

Asks who started your program.

**Returns**: the number of that process.

### cwd

```saqut signature
Result<string> cwd()
```

Asks the current directory. Relative paths start there.

**Returns**: the path.

**Errors**: The directory cannot be read, for example because it was removed.

**Error type**: The system's reason.

### chdir

```saqut signature
Result<void> chdir(path : string)
```

Changes the current directory, for every thread of the program.

**Parameters**

- **path** (`string`): the new directory

**Errors**: The directory cannot be entered.

**Error type**: The system's reason.

### sendSignal

```saqut signature
Result<void> sendSignal(
    pid : int,
    number : int
)
```

Sends a signal to a process by its number. The system may have given the number of an ended process to another one, so for a program you started use [`Process.signal`](/process/#processsignal).

**Parameters**

- **pid** (`int`): the process number, 1 or more
- **number** (`int`): the signal

**Errors**: The process number is not positive, there is no such process, the signal is not valid or you may not send it.

**Error type**: `InvalidArgument` for a process number that is not positive or a signal that is not valid; otherwise the system's reason.

### signals function

```saqut signature
Result<channel<int>> signals(
    numbers : int[]
)
```

Catches signals. They no longer do what they did; their numbers arrive on the channel until it is closed.

**Parameters**

- **numbers** (`int[]`): the signal numbers to catch

**Returns**: a `channel<int>`.

**Errors**: A number is not a signal, or cannot be caught (`SIGKILL`, `SIGSTOP`).

**Error type**: The system's reason.

### SIGHUP

```saqut signature
const SIGHUP : int = 1
```

The terminal was closed.

### SIGINT

```saqut signature
const SIGINT : int = 2
```

`Ctrl+C`.

### SIGQUIT

```saqut signature
const SIGQUIT : int = 3
```

`Ctrl+\`.

### SIGKILL

```saqut signature
const SIGKILL : int = 9
```

Ends a process at once; it cannot be caught.

### SIGUSR1

```saqut signature
const SIGUSR1 : int = 10
```

For your own use.

### SIGUSR2

```saqut signature
const SIGUSR2 : int = 12
```

For your own use.

### SIGPIPE

```saqut signature
const SIGPIPE : int = 13
```

A write to a pipe or a socket that nobody reads.

### SIGTERM

```saqut signature
const SIGTERM : int = 15
```

The polite request to end.

### SIGCHLD

```saqut signature
const SIGCHLD : int = 17
```

A started process ended or stopped.

### SIGCONT

```saqut signature
const SIGCONT : int = 18
```

Continues a stopped process.

### SIGSTOP

```saqut signature
const SIGSTOP : int = 19
```

Stops a process until `SIGCONT`; it cannot be caught.

### SIGWINCH

```saqut signature
const SIGWINCH : int = 28
```

The size of the terminal changed.

## Your own program

The command line arguments and the environment variables of your program are in the [`sys`](/sys/) module: `args()` and `env(name)`.

In the reference: [`exit`](/process/#exit), [`pid`](/process/#pid), [`cwd`](/process/#cwd), [`chdir`](/process/#chdir).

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

## Reading output while it runs

In the reference: [`startProcess`](/process/#startprocess).

It returns while the other program is still running. A `Process` has: [`Process`](/process/#process), [`ProcessInput.write`](/process/#processinputwrite), [`ProcessInput.close`](/process/#processinputclose), [`Process.wait`](/process/#processwait), [`Process.kill`](/process/#processkill).

The input is a `ProcessInput`, the type to write when you pass it to a function: [`ProcessInput`](/process/#processinput).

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

    let text = "";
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

A started program keeps running after yours ends. Call `kill` if you want it stopped. The same is true when the thread that started it dies of a panic: the program is not killed, but its pipes are closed. If it writes to its output after that, the signal `SIGPIPE` can end it ([what stops when](/what-stops-when/)).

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

In the reference: [`signals`](/process/#signals-function).

A **signal** is a message from the operating system, such as the one sent by `Ctrl+C` (number 2). After `signals([2])`, `Ctrl+C` no longer ends the program: the number 2 arrives on the channel, until the channel is closed.

```saqut title="signal.sqt"
import { signals, exec, pid } from "process";

Result<void> work() {
    let interrupts : channel<int> = signals([2])?;

    // Here the program sends the signal to itself; Ctrl+C sends the same one.
    exec("kill", ["-s", "INT", pid() as string])?;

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

## Directory, environment and timeout

`exec` and `startProcess` also take options.

In the reference: [`ProcessOptions`](/process/#processoptions), [`exec`](/process/#exec), [`startProcess`](/process/#startprocess).

```saqut title="options.sqt"
import { exec, ExecResult, ProcessOptions } from "process";
import { mkdir } from "fs";

Result<void> work() {
    mkdir("sub")?;
    let options : ProcessOptions = {directory = "sub"};
    let where : ExecResult = exec("pwd", [], options)?;
    print((where.output as string).trim().endsWith("/sub").toString());

    let clean : ProcessOptions = {environment = []};
    let env : ExecResult = exec("env", [], clean)?;
    print(env.output.length);

    let quick : ProcessOptions = {timeout = 100};
    exec("sleep", ["30"], quick)?;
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
0
exec "sleep": timed out after 100 ms
```

## Looking after a started program

Members of `Process` besides those above: [`Process.pid`](/process/#processpid), [`Process.isRunning`](/process/#processisrunning), [`Process.signal`](/process/#processsignal).

Other functions: [`sendSignal`](/process/#sendsignal), [`parentPid`](/process/#parentpid), [`findProgram`](/process/#findprogram).

Signal numbers have names you can import: `SIGHUP`, `SIGINT`, `SIGQUIT`, `SIGKILL`, `SIGUSR1`, `SIGUSR2`, `SIGPIPE`, `SIGTERM`, `SIGCHLD`, `SIGCONT`, `SIGSTOP`, `SIGWINCH`.

```saqut title="signals.sqt"
import { startProcess, sendSignal, parentPid, findProgram, Process, SIGTERM } from "process";

Result<void> work() {
    let sleeper : Process = startProcess("sleep", ["30"])?;
    print((sleeper.pid() > 0).toString());
    print(sleeper.isRunning().toString());
    sleeper.signal(SIGTERM)?;
    print(sleeper.wait()?);
    print(sleeper.isRunning().toString());

    let other : Process = startProcess("sleep", ["30"])?;
    sendSignal(other.pid(), SIGTERM)?;
    print(other.wait()?);

    print((parentPid() > 0).toString());
    print((findProgram("sh") != null).toString());
    print(findProgram("no-such-program") ?? "not found");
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
true
143
false
143
true
true
not found
```
