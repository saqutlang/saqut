---
title: "spawn"
description: "spawn starts a function as a new thread."
---

`spawn` runs a function on a new thread. The caller continues immediately.

```saqut title="first.sqt"
void greet(name : string, done : channel<bool>) {
    print("hello " + name);
    done.send(true);
}

int main() {
    let done : channel<bool> = channel<bool>(1);
    spawn greet("Ada", done);
    let finished : bool = done.receive() ?? false;
    print("main ends");
    return 0;
}
```

```text output
hello Ada
main ends
```

## Line by line

- `spawn greet("Ada", done);` is a normal call with `spawn` in front.
- `done` is a [channel](/channels/): the new thread puts `true` in it, and `receive()` in `main` waits until it arrives.

A spawned function is a top level function returning `void`. A lambda or a method cannot be spawned.

## Several threads

Results come back through a channel. They may arrive in any order, so the example adds them up:

```saqut title="many.sqt"
void square(n : int, results : channel<int>) {
    results.send(n * n);
}

int main() {
    let results : channel<int> = channel<int>(3);
    for (let i : int = 1; i <= 3; i += 1) {
        spawn square(i, results);
    }
    let total : int = 0;
    for (let i : int = 0; i < 3; i += 1) {
        total += results.receive() ?? 0;
    }
    print(total);
    return 0;
}
```

```text output
14
```

## Waiting for time

`sleep` from the `thread` module pauses only the thread that calls it, here for at least 50 milliseconds:

```saqut title="sleep.sqt"
import { sleep } from "thread";

void late() {
    sleep(50);
    print("late");
}

int main() {
    spawn late();
    print("early");
    return 0;
}
```

```text output
early
late
```

The module also has `yieldNow`, `cpuCount`, `setMaxRunning`, `maxRunning` and `setPreemption`.

## Common mistake

```saqut title="ret.sqt"
int square(n : int) {
    return n * n;
}

int main() {
    spawn square(4);
    return 0;
}
```

```text error
ret.sqt:6:5: error: `spawn` needs a `void` function, `square` returns `int` [SpawnNotVoid]
hint: results come back through a channel
```

## Exercise

Start a thread that adds two numbers, and print the result in `main`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
void add(a : int, b : int, out : channel<int>) {
    out.send(a + b);
}

int main() {
    let out : channel<int> = channel<int>(1);
    spawn add(2, 3, out);
    print(out.receive() ?? 0);
    return 0;
}
```

```text output
5
```

</details>

Next: [channels](/channels/).
