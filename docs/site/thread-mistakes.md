---
title: "Common Thread Mistakes"
description: "Wrong order, a channel never closed, a value used after it moved, and a thread that panics."
---

## Expecting an order

Nothing says which line is printed first here:

```saqut fragment
spawn say("from the thread");
print("from main");
```

If the order matters, wait for the thread:

```saqut title="fixed.sqt"
void say(text : string, done : channel<bool>) {
    print(text);
    done.send(true);
}

int main() {
    let done : channel<bool> = channel<bool>(1);
    spawn say("from the thread", done);
    let ok : bool = done.receive() ?? false;
    print("from main");
    return 0;
}
```

```text output
from the thread
from main
```

## Forgetting to close

`for..in` over a channel waits until it is closed. Nobody closes this one, so every thread ends up waiting:

```saqut title="forgot.sqt"
void produce(c : channel<int>) {
    c.send(1);
}

int main() {
    let c : channel<int> = channel<int>(1);
    spawn produce(c);
    for (const n : int in c) {
        print(n);
    }
    return 0;
}
```

```text panic
fatal: all green threads are asleep (deadlock)
```

The sender should call `c.close()` when it has sent everything.

## Using a value you gave away

```saqut title="moved.sqt"
struct Job {
    name : string;
}

void run(job : Job) {
    print(job.name);
}

int main() {
    let job : Job = {name = "build"};
    spawn run(job);
    job.name = "test";
    return 0;
}
```

```text error
moved.sqt:12:5: error: `job` is used after it was moved by `spawn` [UseAfterMove]
hint: write `copy` at the send to keep the value
```

Write `spawn run(copy job)` to keep it. See [sending values](/sending-values/).

## A panic in another thread

A panic ends only the thread it happens in. The message is printed, and `main` goes on. Do not wait for an answer from a thread that may have died.

```saqut title="dies.sqt" exit=0
void broken(out : channel<int>) {
    let empty : int[] = [];
    out.send(empty[0]);
}

int main() {
    let out : channel<int> = channel<int>(1);
    spawn broken(out);
    print("main goes on");
    return 0;
}
```

```text panic
main goes on
panic: array index out of bounds at dies.sqt:3:14 (thread spawned at dies.sqt:8:5)
```

## Waiting inside a lock

Other threads that want the same lock wait as long as you are inside. Do the slow work outside the `lock` block.

Next: [memory](/memory/).
