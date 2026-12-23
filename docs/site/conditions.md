---
title: "Conditions"
description: "Join conditions with &&, || and !."
---

Three operators build one condition out of several.

```saqut title="first.sqt"
int main() {
    let age : int = 25;
    let hasTicket : bool = true;
    if (age >= 18 && hasTicket) {
        print("come in");
    }
    return 0;
}
```

```text output
come in
```

| Operator | Read it as | True when |
|---|---|---|
| `a && b` | and | both are true |
| `a \|\| b` | or | at least one is true |
| `!a` | not | `a` is false |

## An example

```saqut title="all.sqt"
int main() {
    let day : int = 6;
    let holiday : bool = false;

    let weekend : bool = day == 6 || day == 7;
    let working : bool = !(weekend || holiday);

    print(weekend.toString());
    print(working.toString());
    return 0;
}
```

```text output
true
false
```

## The right side may not run

`&&` stops as soon as its left side is false, and `||` as soon as its left side is true. This is called **short circuit**. It lets the left side protect the right one:

```saqut title="short.sqt"
int main() {
    let people : int = 0;
    let cake : int = 12;
    if (people != 0 && cake / people >= 2) {
        print("two slices each");
    } else {
        print("cannot share");
    }
    return 0;
}
```

```text output
cannot share
```

If `people` is 0, the division is never done. In the other order the program would stop with a panic.

## Mixing and and or

`&&` is applied before `||`. Write parentheses so the reader does not have to remember that:

```saqut title="leap.sqt"
int main() {
    let year : int = 2000;
    let leap : bool = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
    if (leap) {
        print("leap year");
    }
    return 0;
}
```

```text output
leap year
```

## Common mistake

Both sides have to be `bool`:

```saqut title="mixint.sqt"
int main() {
    let a : int = 1;
    if (a && a > 0) {
        print("x");
    }
    return 0;
}
```

```text error
mixint.sqt:3:9: error: operator `&&` needs operands of the same type, found int and bool [TypeMismatch]
hint: convert one side explicitly with `as`
```

## Exercise

Print a message if a number is divisible by both 3 and 5.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let number : int = 30;
    if (number % 3 == 0 && number % 5 == 0) {
        print("divisible by both");
    }
    return 0;
}
```

```text output
divisible by both
```

</details>

Next: [switch](/switch/).
