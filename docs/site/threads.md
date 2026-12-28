---
title: "What Is a Thread"
description: "A thread is one line of work inside a program; a program can have several."
---

In a kitchen you start the washing machine and then cook. You do not stand watching the machine: two jobs go on in the same period. A **thread** is one such job inside a program, a sequence of statements that runs on its own.

Every program has one thread, the one that runs `main`. `spawn` starts another:

```saqut title="first.sqt"
import { sleep } from "thread";

void washing() {
    sleep(50);
    print("washing machine: done");
}

int main() {
    spawn washing();
    print("I start cooking");
    return 0;
}
```

```text output
I start cooking
washing machine: done
```

## Line by line

- `import` brings in `sleep`, which makes a thread wait; here it stands for the time the machine needs.
- `spawn washing();` starts `washing` as a new thread and continues at once.
- `main` does not wait at `spawn`. It goes on to the next statement.
- When `main` returns, the program still waits for the other threads to finish.

Here the washing takes 50 milliseconds, so its line comes last. In general the order in which threads run is **not promised**; if order matters, one thread has to wait for the other through a [channel](/channels/).

saQut threads are **green threads**: the program manages them itself, so starting one is much lighter than starting a thread of the operating system. There is no `async` or `await`: a thread that waits simply stops there while others run.

The threads run on **workers**: operating system threads, one for each processor core unless set otherwise. In 2.0.0 a sleeping thread may never wake up when there are two or more workers and at least as many threads as workers compute without ever waiting; fixed in 2.0.1.

To see how many green threads exist now, call [`threadCount()`](/thread-module/#threadcount) from the `thread` module (new in 2.0.1).

Threads are in beta.

## The order of pages

1. [spawn](/spawn/): starting a thread
2. [Channels](/channels/): passing values between threads
3. [onMessage](/on-message/): reacting to values as they arrive
4. [Sending values](/sending-values/): who owns a value
5. [Locks and atomics](/locks/): data that several threads change
6. [Common thread mistakes](/thread-mistakes/)
7. [What stops when](/what-stops-when/): what a panic ends and closes
