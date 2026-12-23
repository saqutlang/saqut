---
title: "Operators"
description: "Operators compute a new value from one or two values; precedence decides the order."
---

An **operator** is a sign that computes a new value from one or two values, such as `+`.

```saqut title="first.sqt"
int main() {
    print(2 + 3 * 4);
    print((2 + 3) * 4);
    print(17 / 5);
    print(17 % 5);
    return 0;
}
```

```text output
14
20
3
2
```

## Arithmetic

| Operator | Meaning |
|---|---|
| `+` `-` `*` | add, subtract, multiply |
| `/` | divide |
| `%` | remainder of the division |

Dividing two whole numbers gives a whole number: the fraction is dropped, so `17 / 5` is `3`. `%` gives what is left over: `2`. With negative numbers the fraction is dropped toward zero, and the remainder has the sign of the left side. For a fraction in the result, both sides have to be `double`.

```saqut title="negative.sqt"
int main() {
    print(-17 / 5);
    print(-17 % 5);
    print((17.0 / 5.0).toString());
    return 0;
}
```

```text output
-3
-2
3.4
```

## decimal

The arithmetic operators and comparisons also work on [`decimal`](/decimal/); the bit operators do not. `*` and `/` drop everything after the 18th digit behind the point, without rounding.

```saqut title="dec.sqt"
int main() {
    let two : decimal = 2;
    let three : decimal = 3;
    print((two / three).toString());
    return 0;
}
```

```text output
0.666666666666666666
```

## A realistic example

```saqut title="clock.sqt"
int main() {
    const totalSeconds : int = 3725;
    let hours : int = totalSeconds / 3600;
    let minutes : int = totalSeconds % 3600 / 60;
    let seconds : int = totalSeconds % 60;
    print(hours.toString() + ":" + minutes.toString() + ":" + seconds.toString());
    return 0;
}
```

```text output
1:2:5
```

## Order of operations

From the operator applied first to the one applied last. Operators on the same row run from left to right.

| Order | Operators |
|---|---|
| 1 | `x.name`, `x[i]`, `f()` |
| 2 | `-x`, `!x`, `~x` |
| 3 | `as` |
| 4 | `*` `/` `%` |
| 5 | `+` `-` |
| 6 | `<<` `>>` |
| 7 | `&` |
| 8 | `^` |
| 9 | `\|` |
| 10 | `<` `<=` `>` `>=` |
| 11 | `==` `!=` |
| 12 | `&&` |
| 13 | `\|\|` |
| 14 | `??` |

Use parentheses when the order is not obvious. `??` is explained in [opt and empty values](/optional/).

## Bit operators

These work on the individual bits of a whole number:

```saqut title="bits.sqt"
int main() {
    print(6 & 3);
    print(6 | 3);
    print(6 ^ 3);
    print(~6);
    print(1 << 4);
    print(32 >> 2);
    return 0;
}
```

```text output
2
7
5
-7
16
8
```

## Common mistake

Comparisons cannot be chained:

```saqut title="chain.sqt"
int main() {
    let x : int = 5;
    let inside : bool = 0 < x < 10;
    return 0;
}
```

```text error
chain.sqt:3:31: error: comparisons do not chain: `<` and `<` cannot be written together [ComparisonChain]
hint: use parentheses: `(a < b) == c`
```

Write `0 < x && x < 10`.

## Exercise

Print the last digit and the first digit of the number 4729.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    const number : int = 4729;
    print(number % 10);
    print(number / 1000);
    return 0;
}
```

```text output
9
4
```

</details>

Next: [type conversion](/type-casting/).
