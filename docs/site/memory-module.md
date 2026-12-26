---
title: "memory"
description: "Run and inspect the cycle collector."
tableOfContents:
  maxHeadingLevel: 4
---

Functions for the [cycle collector](/memory/#cycles). Most programs never need them.

## Reference

Every name needs an import from `"memory"`. None returns an error.

### collectCycles

```saqut signature
long collectCycles()
```

Frees every unreachable cycle now.

**Returns**: The number of objects and arrays freed; strings are not counted.

### setCycleMode

```saqut signature
void setCycleMode(mode : int)
```

Chooses when the collector runs.

**Parameters**

- **mode** (`int`): 0 automatic (default), 1 only when asked, 2 never (cycles leak)

### CycleStats struct

```saqut signature
struct CycleStats {
    candidates : long;
    collected : long;
    runs : long;
}
```

What the collector did so far.

**Fields**

- **candidates** (`long`): candidates registered
- **collected** (`long`): objects collected
- **runs** (`long`): collections run

### cycleStats

```saqut signature
CycleStats cycleStats()
```

Gives these numbers.

## First example

```saqut title="first.sqt"
import { collectCycles, setCycleMode, cycleStats, CycleStats } from "memory";

class Node {
    public next : opt<Node> = null;
}

void makeSelf() {
    let n = new Node();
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

None of them returns an error.
