---
title: "time"
description: "The clock time and measuring durations."
---

The `time` module has two clocks.

- `long nowMillis()`<br />wall clock time in milliseconds
- `long monotonicNanos()`<br />a clock for measuring durations, in nanoseconds

The **wall clock** tells what time it is and can be changed, for example when the computer's clock is corrected. The **monotonic** clock never goes back, so use it to measure how long something takes: read it twice and subtract. There is no date type yet.

```saqut title="use.sqt"
import { nowMillis, monotonicNanos } from "time";

int main() {
    let start : long = monotonicNanos();
    let total : long = 0;
    for (let i : int = 0; i < 1000; i += 1) {
        total += i as long;
    }
    let elapsed : long = monotonicNanos() - start;
    print(total.toString());
    print((elapsed >= 0).toString());

    let now : long = nowMillis();
    print((now > 1700000000000).toString());
    return 0;
}
```

```text output
499500
true
true
```

The times themselves differ on every run. `print(elapsed.toString());` shows how many nanoseconds the loop took. `nowMillis` counts from the start of 1970 (UTC).
