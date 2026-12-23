---
title: "memory"
description: "Run and inspect the cycle collector."
---

Functions for the [cycle collector](/memory/#cycles). Most programs never need them.

```saqut title="first.sqt"
import { collectCycles, setCycleMode, cycleStats, CycleStats } from "memory";

class Node {
    public next : opt<Node> = null;
}

void makeSelf() {
    let n : Node = new Node();
    n.next = n;
}

int main() {
    setCycleMode(1);
    makeSelf();
    print(collectCycles().toString());
    let s : CycleStats = cycleStats();
    print(s.collected.toString());
    print(s.runs.toString());
    return 0;
}
```

```text output
1
1
1
```

| Signature | What it does |
|---|---|
| `long collectCycles()` | frees every unreachable cycle now; returns the number of objects and arrays freed |
| `void setCycleMode(mode : int)` | 0 automatic (default), 1 only when asked, 2 never (cycles leak) |
| `CycleStats cycleStats()` | `candidates`, `collected` and `runs`, all `long` |

None of them returns an error.
