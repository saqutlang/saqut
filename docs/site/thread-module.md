---
title: "thread"
description: "Control how green threads wait and run."
---

Functions that control [threads](/threads/).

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

| Signature | What it does |
|---|---|
| `void sleep(milliseconds : int)` | the calling thread waits at least this long |
| `void yieldNow()` | other ready threads run once |
| `int cpuCount()` | number of processors |
| `void setMaxRunning(count : int)` | at most this many operating system threads run at once; at least 1 |
| `int maxRunning()` | that limit |
| `void setPreemption(on : bool)` | `true` (default): a thread running over 10 ms while another is ready is interrupted; `false`: it gives up the processor only by itself |

None of them returns an error.
