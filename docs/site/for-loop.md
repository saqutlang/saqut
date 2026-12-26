---
title: "for Loop"
description: "for repeats a block while counting."
---

`for` is a loop for counting: it keeps the start, the condition and the step on one line.

```saqut title="first.sqt"
int main() {
    for (let i = 1; i <= 3; i += 1) {
        print(i);
    }
    return 0;
}
```

```text output
1
2
3
```

## Line by line

`for (let i = 1; i <= 3; i += 1)` has three parts, separated by `;`:

| Part | Runs |
|---|---|
| `let i = 1` | once, before the loop |
| `i <= 3` | before every round; the loop ends when it is false |
| `i += 1` | after every round |

`i` starts as the whole number `1`, so it is an `int`. You may also write `let i : int = 1`.

## Examples

```saqut title="table.sqt"
int main() {
    for (let i = 1; i <= 5; i += 1) {
        print("7 x " + i.toString() + " = " + (7 * i).toString());
    }
    return 0;
}
```

```text output
7 x 1 = 7
7 x 2 = 14
7 x 3 = 21
7 x 4 = 28
7 x 5 = 35
```

A loop inside a loop runs completely for every round of the outer one:

```saqut title="nested.sqt"
int main() {
    for (let row = 1; row <= 3; row += 1) {
        let line = "";
        for (let col = 1; col <= row; col += 1) {
            line += "*";
        }
        print(line);
    }
    return 0;
}
```

```text output
*
**
***
```

## Building a list with the loop

A loop can also give an [array](/arrays/): each `yield` adds one element and the loop goes on.

```saqut title="squares.sqt"
int main() {
    let squares : int[] = for (let i = 1; i <= 5; i += 1) {
        yield i * i;
    };
    print(squares.toString());
    return 0;
}
```

```text output
[1, 4, 9, 16, 25]
```

Mind the `;` in the last `};`: the loop is part of the `let squares` line here. Skip this if it is too much on a first read; [yield](/yield/) explains it in full.

## Common mistake

A variable declared in the header exists only inside the loop:

```saqut title="scope.sqt"
int main() {
    for (let i : int = 0; i < 3; i += 1) {
    }
    print(i);
    return 0;
}
```

```text error
scope.sqt:4:11: error: unknown name `i` [UndefinedName]
```

## Exercise

Print the even numbers from 10 down to 0.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    for (let i = 10; i >= 0; i -= 2) {
        print(i);
    }
    return 0;
}
```

```text output
10
8
6
4
2
0
```

</details>

Next: [for..in](/for-in/).
