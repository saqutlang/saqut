---
title: "Data Types"
description: "A type says what kind of value a name holds and what you can do with it."
---

A **type** says what kind of value a name holds and which operations are allowed on it. You can add two numbers; you cannot divide a city name by two. The compiler checks this before the program runs.

```saqut title="first.sqt"
int main() {
    let age : int = 30;
    let temperature : double = 21.5;
    let raining : bool = false;
    let city : string = "Izmir";

    print(age);
    print(temperature.toString());
    print(raining.toString());
    print(city);
    return 0;
}
```

```text output
30
21.5
false
Izmir
```

`print` accepts a `string` or an `int`. For other types, `.toString()` turns the value into text.

## The basic types

| Type | Holds | Example |
|---|---|---|
| `int` | whole number | `-3`, `0`, `42` |
| `uint`, `long`, `ulong`, `byte` | whole numbers with other ranges | see [number types](/numbers/) |
| `double` | number with a decimal point, approximate | `21.5` |
| [`decimal`](/decimal/) | number with a decimal point, exact, for money | `19.90` |
| `bool` | `true` or `false` | `true` |
| `string` | text | `"Izmir"` |

There is no separate type for a single character: one letter is a `string` of length 1.

Later pages add types built from these: [arrays](/arrays/), [structs](/structs/), [enums](/enums/) and [classes](/classes/).

## Leaving the type out

The examples on this page write every type so that you can see it. When the first value shows the type on the same line, you may leave it out: `let age = 30;` is an `int`, `let city = "Izmir";` is a `string`. A `uint`, `long`, `ulong`, `byte` or `decimal` has to be written. [Variables](/variables/) gives the full rule.

## Common mistake

A value never changes type on its own, not even from a whole number to a decimal one:

```saqut title="mix.sqt"
int main() {
    let age : int = 30;
    let height : double = 1.75;
    let sum : double = age + height;
    return 0;
}
```

```text error
mix.sqt:4:24: error: operator `+` needs operands of the same type, found int and double [TypeMismatch]
hint: convert one side explicitly with `as`
```

The fix is to say the conversion: `(age as double) + height`. See [type conversion](/type-casting/).

## Exercise

Describe a book with four variables: name, number of pages, price and whether it is sold. Print all four.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let name : string = "Ada";
    let pages : int = 320;
    let price : double = 12.5;
    let sold : bool = true;
    print(name);
    print(pages);
    print(price.toString());
    print(sold.toString());
    return 0;
}
```

```text output
Ada
320
12.5
true
```

</details>

Next: [number types](/numbers/).
