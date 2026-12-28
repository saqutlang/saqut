---
title: "Memory"
description: "saQut frees memory by counting references; a collector handles cycles; weak does not keep alive."
---

Every value you make takes memory. In saQut you do not give it back yourself: it is freed when nothing uses it any more.

```saqut title="first.sqt"
struct Page {
    text : string;
}

void work() {
    let page : Page = {text = "draft"};
    print(page.text);
}

int main() {
    work();
    return 0;
}
```

```text output
draft
```

`page` is made inside `work`. When `work` ends, nothing refers to it and its memory is freed.

## Reference counting

Each object keeps a count of the **references** to it, the names, fields and array elements that point at it. When the count reaches 0 the object is freed at once. Nothing has to search the memory for it.

## Cycles

Two objects that point at each other never reach 0, even when nothing else uses them. Such a ring is called a **cycle**. saQut has a **cycle collector** that finds and frees them on its own. You do not need to do anything.

The collector is a small **garbage collector**, and it costs a pause. To find a ring it has to search the objects that may belong to one and everything they point at. While it searches, the thread that owns them waits; other threads go on. The more data it has to walk, the longer the pause. A program with one thread pauses as a whole. Data whose types can never form a ring does not start the collector.

The `memory` module lets you run it by hand (`collectCycles`), read what it did (`cycleStats`) or change its mode (`setCycleMode`: 0 automatic, 1 manual, 2 off; with 2, cycles leak).

```saqut title="cycle.sqt"
import { collectCycles, cycleStats, CycleStats } from "memory";

class Node {
    public next : opt<Node> = null;
}

void makeRing() {
    let a = new Node();
    let b = new Node();
    a.next = b;
    b.next = a;
}

int main() {
    makeRing();
    print(collectCycles().toString());
    let stats : CycleStats = cycleStats();
    print(stats.collected.toString());
    return 0;
}
```

```text output
2
2
```

## weak

A `weak<T>` reference points at a class object without keeping it alive. `get()` gives the object, or `null` once it is gone. It is useful for a link back, such as from a child to its parent. It is optional: without it cycles are still collected.

```saqut title="weak.sqt"
class Item {
    public name : string;

    Item(name : string) {
        this.name = name;
    }
}

int main() {
    let strong : opt<Item> = new Item("book");
    let link : weak<Item> = weak(strong ?? new Item("none"));

    let first : opt<Item> = link.get();
    if (first != null) {
        print("still here");
    }

    first = null;
    strong = null;
    if (link.get() == null) {
        print("gone");
    }
    return 0;
}
```

```text output
still here
gone
```

## Common mistake

`weak` works only with class objects:

```saqut title="weakarr.sqt"
int main() {
    let numbers : int[] = [1];
    let w : weak<int[]> = weak(numbers);
    return 0;
}
```

```text error
weakarr.sqt:3:13: error: `weak<T>` needs a class type, found int[] [TypeMismatch]
hint: numbers, strings, arrays, structs and interfaces cannot be weak targets
weakarr.sqt:3:32: error: `weak(x)` needs a class object, found int[] [TypeMismatch]
hint: only class objects can be weak targets
```
