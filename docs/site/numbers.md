---
title: "Number Types"
description: "saQut has five whole number types, and double and decimal for numbers with a fraction."
---

saQut has several number types because they differ in **size** (how much memory a value takes) and therefore in the smallest and largest value they can hold.

```saqut title="first.sqt"
int main() {
    let people : int = 1200;
    let worldPeople : long = 8000000000;
    let pixel : byte = 255;
    let ratio : double = 0.75;

    print(people);
    print(worldPeople.toString());
    print(pixel.toString());
    print(ratio.toString());
    return 0;
}
```

```text output
1200
8000000000
255
0.75
```

## The types

A **bit** is a 0 or a 1. More bits give a wider range. A **signed** type holds negative numbers; an **unsigned** one does not.

| Type | Bits | Signed | Smallest | Largest | Choose it when |
|---|---:|---|---:|---:|---|
| `int` | 32 | yes | -2147483648 | 2147483647 | counting; this is the default choice |
| `uint` | 32 | no | 0 | 4294967295 | the value cannot be negative and may pass 2 billion, or you work with bit patterns |
| `long` | 64 | yes | -9223372036854775808 | 9223372036854775807 | `int` is too small: large totals, milliseconds, file sizes |
| `ulong` | 64 | no | 0 | 18446744073709551615 | large values that cannot be negative, such as hashes |
| `byte` | 8 | no | 0 | 255 | raw data: one byte of a file, one color channel |
| `double` | 64 | yes | | | measurements and other numbers with a fraction |
| [`decimal`](/decimal/) | 128 | yes | about -1.7 × 10^20 | about 1.7 × 10^20 | money: a fraction that must be exact |

You can ask the language for the limits:

```saqut title="limits.sqt"
int main() {
    print(int.min);
    print(int.max);
    print(uint.max.toString());
    print(long.min.toString());
    print(long.max.toString());
    print(ulong.max.toString());
    print(byte.max.toString());
    return 0;
}
```

```text output
-2147483648
2147483647
4294967295
-9223372036854775808
9223372036854775807
18446744073709551615
255
```

`uint` is not a safety net against negative numbers: subtracting below zero does not stop the program, it wraps to a very large number.

## When a result does not fit

A whole number that passes the end of its range **wraps**: it continues from the other end. The program does not stop.

```saqut title="wrap.sqt"
int main() {
    let a : int = 2147483647;
    a += 1;
    print(a);

    let small : byte = 250;
    small += 10;
    print(small.toString());

    let u : uint = 0;
    u -= 1;
    print(u.toString());
    return 0;
}
```

```text output
-2147483648
4
4294967295
```

Choose a type whose range is clearly larger than the values you expect. A value written directly in the code is checked by the compiler:

```saqut title="toobig.sqt"
int main() {
    let pixel : byte = 300;
    return 0;
}
```

```text error
toobig.sqt:2:24: error: the literal 300 does not fit byte [LiteralOutOfRange]
hint: use a wider type or `as`
```

## Which type does a written number have?

The number takes its type from the place it is written in: `let x : long = 5;` makes `5` a `long`. With nothing to decide it, a whole number is an `int` and a number with a point is a `double`. So `let x = 5;` is an `int`; for a `long` you write the type. A number can also be written in hexadecimal, such as `0xff`.

## Different number types do not mix

```saqut title="mixsign.sqt"
int main() {
    let a : int = 5;
    let b : uint = 5;
    print(a + b);
    return 0;
}
```

```text error
mixsign.sqt:4:11: error: operator `+` needs operands of the same type, found int and uint [TypeMismatch]
hint: convert one side explicitly with `as`
```

Convert one side with [`as`](/type-casting/).

## `double` is approximate

A `double` stores most decimal fractions only approximately:

```saqut title="dbl.sqt"
int main() {
    let a : double = 0.1;
    let b : double = 0.2;
    print((a + b).toString());
    print((1.0 / 0.0).toString());
    return 0;
}
```

```text output
0.30000000000000004
inf
```

Do not use `double` to compare money amounts for equality; count the smallest unit (cents) in an `int` or `long`, or use [`decimal`](/decimal/). Dividing a `double` by zero gives `inf` (infinity). Dividing a whole number by zero stops the program with a **panic**, an error the program cannot continue from:

```saqut title="div0.sqt"
int main() {
    let people : int = 0;
    print(100 / people);
    return 0;
}
```

```text panic
panic: division by zero or INT_MIN / -1 at div0.sqt:3:11
```

## Reading a number from text

```saqut title="parse.sqt"
int main() {
    let text : string = "4294967295";
    let count : uint = text as uint;
    print(count.toString());
    return 0;
}
```

```text output
4294967295
```

If the text is not a number, `as` panics. [Errors](/errors/) shows the form that returns an error value instead.

## Exercise

How many seconds are there in 36500 days? The answer does not fit in an `int`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    const secondsPerDay : long = 86400;
    let days : long = 36500;
    print((days * secondsPerDay).toString());
    return 0;
}
```

```text output
3153600000
```

</details>

Next: [bool](/bool/).
