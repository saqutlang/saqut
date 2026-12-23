---
title: "if and else"
description: "if runs a block only when a condition is true."
---

`if` runs a block of statements only when a condition is true.

```saqut title="first.sqt"
int main() {
    let temperature : int = 31;
    if (temperature > 30) {
        print("It is hot");
    }
    print("Done");
    return 0;
}
```

```text output
It is hot
Done
```

## Line by line

- `if (temperature > 30)`: the **condition** is in parentheses and is a [`bool`](/bool/).
- The **block** between `{` and `}` runs when the condition is `true` and is skipped otherwise.
- `print("Done")` is after the block, so it always runs.

## else

`else` is what happens otherwise. With `else if` you test several conditions from top to bottom; only the first true one runs.

```saqut title="chain.sqt"
int main() {
    let score : int = 72;
    if (score >= 85) {
        print("excellent");
    } else if (score >= 50) {
        print("passed");
    } else {
        print("failed");
    }
    return 0;
}
```

```text output
passed
```

A variable declared inside a block exists only until its `}`.

## if that gives a value

`if` can also produce a value. `yield` says which value each branch gives, and the statement ends with `;`.

```saqut title="value.sqt"
int main() {
    let price : int = 200;
    let member : bool = true;
    let discount : int = if (member) {
        yield price / 10;
    } else {
        yield 0;
    };
    print(price - discount);
    return 0;
}
```

```text output
180
```

With an `else` the result has the type of the values. Without one the result may be empty: see [yield](/yield/).

## Common mistakes

The parentheses are required:

```saqut title="noparen.sqt"
int main() {
    let x : int = 3;
    if x > 1 {
        print("yes");
    }
    return 0;
}
```

```text error
noparen.sqt:3:8: error: `(` expected (`if (condition)` parentheses), found: `x` [ExpectedToken]
```

A number is not a condition. Write `count > 0`:

```saqut title="notbool.sqt"
int main() {
    let count : int = 1;
    if (count) {
        print("some");
    }
    return 0;
}
```

```text error
notbool.sqt:3:9: error: a condition must be bool, found int [ConditionNotBool]
hint: write the comparison explicitly, for example `x != 0`
```

## Exercise

Print whether a number is positive, negative or zero.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let number : int = -4;
    if (number > 0) {
        print("positive");
    } else if (number < 0) {
        print("negative");
    } else {
        print("zero");
    }
    return 0;
}
```

```text output
negative
```

</details>

Next: [conditions](/conditions/).
