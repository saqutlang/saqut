---
title: "thread"
description: "Control how green threads wait and run."
tableOfContents:
  maxHeadingLevel: 4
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

None of them returns an error.

## Reference

These functions need an import from `"thread"`.

### sleep

```saqut signature
void sleep(milliseconds : int)
```

Makes the calling thread wait at least this long; other threads run meanwhile.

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

