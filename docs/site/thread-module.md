---
title: "thread"
description: "Control how green threads wait and run."
tableOfContents:
  maxHeadingLevel: 4
---

Functions that control [threads](/threads/).

## Quick answers

| I want to… | Use |
|---|---|
| wait for a while | [`sleep`](/thread-module/#sleep) |
| know how many green threads there are (new in 2.0.1) | [`threadCount`](/thread-module/#threadcount) |
| let other threads run | [`yieldNow`](/thread-module/#yieldnow) |
| know the number of processor cores | [`cpuCount`](/thread-module/#cpucount) |
| limit how many run at once | [`setMaxRunning`](/thread-module/#setmaxrunning) |

## First example

```saqut title="first.sqt"
import { sleep, yieldNow, cpuCount, setMaxRunning, maxRunning, setPreemption } from "thread";

void slow() {
    sleep(20);
    print("slow thread");
}

int main() {
    print((cpuCount() >= 1).toString());
    setMaxRunning(1);
    print(maxRunning());
    setPreemption(true);
    spawn slow();
    yieldNow();
    print("main");
    return 0;
}
```

```text output
true
1
main
slow thread
```

None of them returns an error.

## Reference

These functions need an import from `"thread"`.

### threadCount

*New in 2.0.1.*

```saqut signature
int threadCount()
```

Gives the number of green threads that live now. `main` is one of them, and so are the threads that the standard library started for you (a server, for example, has some of its own). A thread that has just sent its last value may still be counted for a moment.

To count only **your** threads, keep a counter of your own in an [`atomic`](/locks/):

```saqut title="counting.sqt"
import { sleep } from "thread";

void work(running : atomic<int>, go : channel<bool>) {
    running.add(1);
    go.receive();
    running.add(-1);
}

int main() {
    let running : atomic<int> = atomic<int>(0);
    let go : channel<bool> = channel<bool>(3);
    for (let i : int = 0; i < 3; i += 1) {
        spawn work(running, copy go);
    }
    while (running.get() < 3) {
        sleep(1);
    }
    print(running.get());
    for (let i : int = 0; i < 3; i += 1) {
        go.send(true);
    }
    return 0;
}
```

```text output
3
```

### sleep

```saqut signature
void sleep(milliseconds : int)
```

Makes the calling thread wait at least this long; other threads run meanwhile. In 2.0.0 it may never wake up while [computing threads keep every worker busy](/threads/); fixed in 2.0.1.

**Parameters**

- **milliseconds** (`int`): how long to wait

### yieldNow

```saqut signature
void yieldNow()
```

Lets the other ready threads run once.

### cpuCount

```saqut signature
int cpuCount()
```

Gives the number of processors.

### setMaxRunning

```saqut signature
void setMaxRunning(count : int)
```

Sets how many operating system threads may run at once.

**Parameters**

- **count** (`int`): the limit; values below 1 count as 1

### maxRunning

```saqut signature
int maxRunning()
```

Gives that limit.

### setPreemption

```saqut signature
void setPreemption(on : bool)
```

With `true` (the default), a thread that runs over 10 ms while another one is ready is interrupted. With `false`, it gives up the processor only by itself: by waiting, [`sleep`](/thread-module/#sleep) or [`yieldNow`](/thread-module/#yieldnow).

**Parameters**

- **on** (`bool`): turns interrupting on or off

