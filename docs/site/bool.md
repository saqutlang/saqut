---
title: "Bool"
description: "A bool holds one of two values, true or false."
---

A `bool` holds one of two values: `true` or `false`. It is the answer to a yes or no question.

```saqut title="first.sqt"
int main() {
    let age : int = 20;
    let adult : bool = age >= 18;
    print(adult.toString());
    print((age == 21).toString());
    return 0;
}
```

```text output
true
false
```

## Line by line

- `age >= 18` is a **comparison**. Its result is a `bool`.
- `==` asks whether two values are equal. A single `=` gives a value to a variable.

| Comparison | Question |
|---|---|
| `==` | equal? |
| `!=` | different? |
| `<`, `<=` | smaller? smaller or equal? |
| `>`, `>=` | larger? larger or equal? |

## A realistic example

```saqut title="compare.sqt"
int main() {
    let stock : int = 0;
    let ordered : bool = false;

    let empty : bool = stock == 0;
    let mustOrder : bool = empty && !ordered;

    print(empty.toString());
    print(mustOrder.toString());
    return 0;
}
```

```text output
true
true
```

`&&` means "and", `!` means "not". [Conditions](/conditions/) explains them.

## Common mistake

A number is not a `bool`:

```saqut title="notbool.sqt"
int main() {
    let done : bool = 1;
    return 0;
}
```

```text error
notbool.sqt:2:23: error: cannot initialize bool variable `done` with int [TypeMismatch]
hint: convert explicitly with `as`
```

## Exercise

Store in a `bool` whether 14 is even. A number is even when the remainder of dividing it by 2, written `number % 2`, is 0.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let number : int = 14;
    let even : bool = number % 2 == 0;
    print(even.toString());
    return 0;
}
```

```text output
true
```

</details>

Next: [text](/text/).
