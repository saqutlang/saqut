---
title: "What Stops When"
description: "Which event is only an error, which ends one thread, and which ends the whole program."
---

When something goes wrong, one of three things happens:

- **An error**: nothing stops. The function gives you a [`Result`](/errors/) and you decide what to do.
- **A thread stops**: that [thread](/threads/) ends with a **panic** (a stop caused by a mistake in the program, which cannot be caught). The other threads go on.
- **The program stops**: everything ends. The exit code (the number the program leaves to the system) is 101.

| Event | Result | How to prevent it |
|---|---|---|
| Work that gives a `Result` fails: no such file, connection lost, text is not a number | error | `catch`, `?` or `??` |
| Index out of bounds, division by zero or stack overflow in a thread started with `spawn` | only that thread | check first: `i < list.length`, `b != 0`, an end for the recursion |
| Panic in an `onMessage` callback of such a thread | only that thread, with all its callbacks | the same |
| Panic inside a `lock` block | that thread; after it, every thread that locks that mutex panics too | check outside the `lock` for anything that could panic |
| Panic in `main` or in a callback of `main` | the whole program | give the risky work to another thread with `spawn` |
| `main` waits on a channel for a thread that died | the whole program (deadlock), or an endless wait | send a `Result` from the thread |
| A separate program that you started crashes | not even an error: you get its exit code | check the exit code |

## Result: the program goes on

```saqut title="result.sqt"
import { readFile } from "fs";

int main() {
    let data : byte[] = readFile("missing.txt") catch e {
        print(e.message);
        yield [];
    };
    let n : int = int.parse("x") ?? 0;
    print(n);
    print("still running");
    return 0;
}
```

```text output
readFile "missing.txt": No such file or directory
0
still running
```

## Panic in a spawned thread

The message is printed, that thread ends and `main` goes on. The exit code of the program stays the number `main` returns (0 here). So the message is the only sign that a thread died.

Going past the end of an array:

```saqut title="index.sqt" exit=0
void broken() {
    let empty : int[] = [];
    print(empty[0]);
}

int main() {
    spawn broken();
    print("main goes on");
    return 0;
}
```

```text panic
main goes on
panic: array index out of bounds at index.sqt:3:11 (thread spawned at index.sqt:7:5)
```

Dividing by zero:

```saqut title="div.sqt" exit=0
void broken(by : int) {
    print(10 / by);
}

int main() {
    spawn broken(0);
    print("main goes on");
    return 0;
}
```

```text panic
main goes on
panic: division by zero or INT_MIN / -1 at div.sqt:2:11 (thread spawned at div.sqt:6:5)
```

Stack overflow. The **stack** is the limited memory that holds function calls; a function that keeps calling itself fills it. Today this message shows `<unknown>:0:0` instead of a line number.

```saqut title="stack.sqt" exit=0
int endless(n : int) {
    return endless(n + 1) * 3 + 1;
}

void broken() {
    print(endless(0));
}

int main() {
    spawn broken();
    print("main goes on");
    return 0;
}
```

```text panic
main goes on
panic: stack overflow at <unknown>:0:0 (thread spawned at stack.sqt:10:5)
```

## Panic in an onMessage callback

All [`onMessage`](/on-message/) callbacks of a thread belong to that thread. If one panics, all of them end. The callback set up for `words` does not run any more:

```saqut title="cb.sqt" exit=0
import { sleep } from "thread";

void listen(numbers : channel<int>, words : channel<string>) {
    words.onMessage(void(word : string) {
        print(word);
    });
    numbers.onMessage(void(i : int) {
        let empty : int[] = [];
        print(empty[i]);
    });
}

int main() {
    let numbers : channel<int> = channel<int>(1);
    let words : channel<string> = channel<string>(1);
    spawn listen(numbers, words);
    numbers.send(0);
    sleep(100);
    words.send("anyone there?");
    words.close();
    numbers.close();
    print("main goes on");
    return 0;
}
```

```text panic
panic: array index out of bounds at cb.sqt:9:15 (thread spawned at cb.sqt:16:5)
main goes on
```

## Panic inside lock

A panic cuts the [`lock`](/locks/) block in half, so the protected value may be half done. That is why the mutex is **poisoned**: every later `lock` panics. If `main` does it, the program ends.

```saqut title="lock.sqt"
void hold(m : mutex<int>, ready : channel<bool>) {
    lock (m as v) {
        ready.send(true);
        let empty : int[] = [];
        v = empty[0];
    }
}

int main() {
    let m : mutex<int> = mutex<int>(5);
    let ready : channel<bool> = channel<bool>(1);
    spawn hold(m, ready);
    let ok : bool = ready.receive() ?? false;
    lock (m as v) {
        print(v);
    }
    return 0;
}
```

```text panic
panic: array index out of bounds at lock.sqt:5:13 (thread spawned at lock.sqt:12:5)
panic: mutex is poisoned at lock.sqt:14:5
```

## Panic in main: the program ends

The other thread is cut off; `slow thread: done` is never printed.

```saqut title="main.sqt"
import { sleep } from "thread";

void slow() {
    sleep(1000);
    print("slow thread: done");
}

int main() {
    spawn slow();
    let empty : int[] = [];
    print(empty[0]);
    return 0;
}
```

```text panic
panic: array index out of bounds at main.sqt:11:11
```

## Waiting for a thread that died

`main` waits for the answer on a [channel](/channels/), but the thread that should write it is dead. If every thread is waiting, the program sees it and stops with a **deadlock** (everyone waits for someone else):

```saqut title="dead.sqt"
void average(total : int, count : int, out : channel<int>) {
    out.send(total / count);
}

int main() {
    let out : channel<int> = channel<int>(1);
    spawn average(10, 0, out);
    print(out.receive() ?? 0);
    return 0;
}
```

```text panic
panic: division by zero or INT_MIN / -1 at dead.sqt:2:14 (thread spawned at dead.sqt:7:5)
fatal: all green threads are asleep (deadlock)
```

It does not always end this way. If another thread waits for something from the network (a server inside `accept`, for example), the program does not stop; `main` waits for ever.

The fix: turn the case that can go wrong into a `Result` and send that through the channel. The thread does not die and the answer always arrives.

```saqut title="fixed.sqt"
Result<int> divide(total : int, count : int) {
    if (count == 0) {
        return Error("count is zero");
    }
    return total / count;
}

void average(total : int, count : int, out : channel<Result<int>>) {
    out.send(divide(total, count));
}

int main() {
    let out : channel<Result<int>> = channel<Result<int>>(1);
    spawn average(10, 0, out);
    let answer : Result<int> = out.receive() else {
        return 1;
    };
    let value : int = answer catch e {
        print(e.message);
        yield 0;
    };
    print(value);
    return 0;
}
```

```text output
count is zero
0
```

## When a separate program crashes

A program you start with [`process`](/process/) is a separate **process**: it has its own memory. Its crash does not touch yours. Here `sh` kills itself with the signal for an invalid memory access (11); the exit code is 128 + 11.

```saqut title="proc.sqt"
import { exec, ExecResult } from "process";

Result<void> run() {
    let crashed : ExecResult = exec("sh", ["-c", "kill -SEGV $$"])?;
    print(crashed.code);
    print("the program goes on");
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
139
the program goes on
```

## What happens to open things on a panic

When a thread dies of a panic, the files, connections, servers and HTTP requests that it opened and still holds are closed. The other side does not wait for ever:

```saqut title="closes.sqt" exit=0
import { tcpListen, tcpConnect, Listener, Connection } from "net";

void talk(connection : Connection) {
    let data : byte[] = [];
    print(data[0]);
}

Result<void> run() {
    let server : Listener = tcpListen("127.0.0.1", 0)?;
    let client : Connection = tcpConnect("127.0.0.1", server.port, 5000)?;
    let accepted : Connection = server.accept()? else {
        return;
    };
    spawn talk(accepted);
    let answer : byte[] = client.read(100)?;
    if (answer.isEmpty()) {
        print("the connection was closed");
    }
    client.close();
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text panic
panic: array index out of bounds at closes.sqt:5:11 (thread spawned at closes.sqt:14:5)
the connection was closed
```

For an HTTP request that was not answered, the client gets `500` (server error) at once:

```saqut title="h500.sqt" exit=0
import { httpListen, httpGet, HttpServer, HttpExchange, HttpResponse } from "http";

void handle(exchange : HttpExchange) {
    let names : string[] = [];
    print(names[0]);
}

void serve(server : HttpServer) {
    while (true) {
        let exchange : HttpExchange = server.accept() catch e {
            print(e.message);
            return;
        } else {
            break;
        };
        spawn handle(exchange);
    }
}

Result<void> run() {
    let server : HttpServer = httpListen("127.0.0.1", 0)?;
    spawn serve(copy server);
    let answer : HttpResponse = httpGet("http://127.0.0.1:" + (server.port as string) + "/")?;
    print(answer.status);
    server.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text panic
panic: array index out of bounds at h500.sqt:5:11 (thread spawned at h500.sqt:16:9)
500
```

### A normal end closes nothing by itself

If a thread ends without a panic, what it opened stays open. Closing is your job: `close()`. Below, two threads lock a file. The first does not close it, the second does; `tryLock` tells whether the lock could be taken.

```saqut title="normal.sqt"
import { openWrite, File } from "fs";

void forgets(done : channel<bool>) {
    let file : File = openWrite("a.lock") catch e {
        print(e.message);
        done.send(false);
        return;
    };
    file.lock() catch e {
        print(e.message);
    };
    done.send(true);
}

void closes(done : channel<bool>) {
    let file : File = openWrite("b.lock") catch e {
        print(e.message);
        done.send(false);
        return;
    };
    file.lock() catch e {
        print(e.message);
    };
    file.close();
    done.send(true);
}

Result<void> run() {
    let done : channel<bool> = channel<bool>(1);
    spawn forgets(done);
    let first : bool = done.receive() ?? false;
    spawn closes(done);
    let second : bool = done.receive() ?? false;

    let a : File = openWrite("a.lock")?;
    let b : File = openWrite("b.lock")?;
    print(a.tryLock()?);
    print(b.tryLock()?);
    a.close();
    b.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
false
true
```

### Who owns it

A panic closes only what **the dead thread owns**:

- A file or connection that is [moved](/sending-values/) with `spawn` or `send` belongs to the receiving thread.
- A copy made with `copy` can be used, but the owner does not change.
- A struct you build by hand, `{id = c.id, ...}`, does not carry the ownership. Send the value that `open...`, `accept` or `tcpConnect` gave you.

```saqut title="owner.sqt" exit=0
import { openWrite, File } from "fs";

// Takes a file and then panics. The lock on "alive" opens again when this thread is dead.
void crash(file : File, alive : string, ready : channel<bool>) {
    let own : File = openWrite(alive) catch e {
        print(e.message);
        ready.send(false);
        return;
    };
    own.lock() catch e {
        print(e.message);
    };
    ready.send(true);
    let empty : int[] = [];
    print(empty[0]);
}

// Waits until the thread above is dead, then asks whether `path` is still locked.
Result<void> report(label : string, alive : string, path : string, ready : channel<bool>) {
    let started : bool = ready.receive() ?? false;
    let after : File = openWrite(alive)?;
    after.lock()?;
    after.close();

    let other : File = openWrite(path)?;
    if (other.tryLock()?) {
        print(label + ": closed");
    } else {
        print(label + ": still open");
    }
    other.close();
    return;
}

Result<void> run() {
    let ready : channel<bool> = channel<bool>(1);

    let moved : File = openWrite("moved.lock")?;
    moved.lock()?;
    spawn crash(moved, "alive1", ready);
    report("moved", "alive1", "moved.lock", ready)?;

    let copied : File = openWrite("copied.lock")?;
    copied.lock()?;
    spawn crash(copy copied, "alive2", ready);
    report("copied", "alive2", "copied.lock", ready)?;
    copied.close();

    let original : File = openWrite("rebuilt.lock")?;
    original.lock()?;
    let rebuilt : File = {id = original.id, path = original.path};
    spawn crash(rebuilt, "alive3", ready);
    report("rebuilt", "alive3", "rebuilt.lock", ready)?;
    original.close();
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text panic
panic: array index out of bounds at owner.sqt:15:11 (thread spawned at owner.sqt:40:5)
moved: closed
panic: array index out of bounds at owner.sqt:15:11 (thread spawned at owner.sqt:45:5)
copied: still open
panic: array index out of bounds at owner.sqt:15:11 (thread spawned at owner.sqt:52:5)
rebuilt: still open
```

## If you do not want it to stop

- Handle the `Result` of work that can fail with `catch`, `?` or `??`.
- Check `length` before an index and zero before a division; give recursion an end.
- Do work that could panic on bad input in a separate thread, not in `main`.
- If someone waits for an answer, send a `Result` from the thread instead of letting it panic.
- Do not do work that could panic inside `lock`.
- Close what you opened with `close()`, or move it to another thread.
- Run work you do not trust, or that may crash, as a separate program with [`startProcess`](/process/).

Next: [memory](/memory/).
