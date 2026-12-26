---
title: "while Loop"
description: "while repeats a block as long as a condition is true."
---

A **loop** repeats a block. `while` repeats it as long as its condition is true.

```saqut title="first.sqt"
int main() {
    let count = 1;
    while (count <= 3) {
        print(count);
        count += 1;
    }
    print("end");
    return 0;
}
```

```text output
1
2
3
end
```

## Line by line

1. The condition `count <= 3` is tested.
2. If it is true, the block runs and the program goes back to step 1.
3. If it is false, the program continues after the block.

If the condition is false at the start, the block never runs. If nothing in the block can make it false, the loop never ends; stop such a program with `Ctrl+C`.

## When the number of rounds is not known

```saqut title="halve.sqt"
int main() {
    let number = 100;
    let steps = 0;
    while (number > 1) {
        number /= 2;
        steps += 1;
    }
    print(steps);
    return 0;
}
```

```text output
6
```

## Building a list with the loop

A loop can also give an [array](/arrays/): each `yield` adds one element and the loop goes on.

```saqut title="halves.sqt"
int main() {
    let n = 40;
    let halves : int[] = while (n > 1) {
        yield n;
        n /= 2;
    };
    print(halves.toString());
    return 0;
}
```

```text output
[40, 20, 10, 5, 2]
```

Mind the `;` in the last `};`: the loop is part of the `let halves` line here. Skip this if it is too much on a first read; [yield](/yield/) explains it in full.

## Common mistake

The variable in the condition has to change, so it cannot be a `const`:

```saqut title="constw.sqt"
int main() {
    const count : int = 0;
    while (count < 3) {
        count += 1;
    }
    return 0;
}
```

```text error
constw.sqt:4:9: error: cannot assign to `count`: it is declared const [AssignToConst]
hint: declare it with `let` if it has to change
```

saQut has no `do while` loop. To run a block at least once, write `while (true)` and leave it with [`break`](/break-continue/).

## Exercise

Add the numbers from 1 to 10.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let n = 10;
    let total = 0;
    while (n > 0) {
        total += n;
        n -= 1;
    }
    print(total);
    return 0;
}
```

```text output
55
```

</details>

Next: [for loop](/for-loop/).
