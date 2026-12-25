---
title: "Type Conversion"
description: "The as operator turns a value of one type into another, only where you write it."
---

`as` makes a value of another type from a value. saQut converts only where you write `as`.

```saqut title="first.sqt"
int main() {
    let total : int = 7;
    let count : int = 2;
    let average : double = (total as double) / (count as double);
    print(average.toString());
    return 0;
}
```

```text output
3.5
```

## Line by line

`total as double` is the number 7 as a `double`. `total` itself does not change. Without the conversion `7 / 2` would be `3`.

## Between numbers

Going to a wider type, such as `int` to `long`, keeps the value. Going to a narrower one can change it, without a warning and without stopping:

```saqut title="narrow.sqt"
int main() {
    let big : int = 300;
    print((big as byte).toString());
    let negative : int = -1;
    print((negative as uint).toString());
    let price : double = -7.9;
    print(price as int);
    return 0;
}
```

```text output
44
4294967295
-7
```

- A whole number that does not fit keeps only its lowest bits.
- `double` to a whole number drops the fraction. A value outside the range becomes the nearest limit.

## Saying how to convert

A word between `<` and `>` picks the rule:

```saqut title="modes.sqt"
int main() {
    let big : int = 300;
    print((big as<clamp> byte).toString());
    print((big as<wrap> byte).toString());
    let x : double = 2.5;
    print(x as<truncate> int);
    print(x as<round> int);
    print(x as<floor> int);
    print(x as<ceil> int);
    return 0;
}
```

```text output
255
44
2
3
2
3
```

| Form | Rule |
|---|---|
| `as<clamp>` | stop at the nearest limit |
| `as<wrap>` | keep the lowest bits |
| `as<truncate>` | drop the fraction |
| `as<round>` | nearest whole number; .5 goes away from zero |
| `as<floor>` | the next lower whole number |
| `as<ceil>` | the next higher whole number |

## decimal

[`decimal`](/decimal/) converts to and from the other number types only with `as`:

```saqut title="dec.sqt"
int main() {
    let count : int = 3;
    let price : decimal = 19.90;
    let total : decimal = price * (count as decimal);
    print(total.toString());
    print(total as int);
    print(total as<round> int);
    return 0;
}
```

```text output
59.7
59
60
```

`decimal` to a whole number drops the fraction and stops at the limits of the type; `as<round>`, `as<floor>` and `as<ceil>` work too. `decimal` to `byte` is not allowed.

## Text and numbers

```saqut title="texts.sqt"
int main() {
    let port : int = "8080" as int;
    print(port + 1);
    print(255 as<hexadecimal> string);
    print(5 as<binary> string);
    print("ff" as<hexadecimal> int);
    return 0;
}
```

```text output
8081
ff
101
255
```

## Text and bytes

`bytes as string` treats the bytes as UTF-8 text and does **not** check them: invalid bytes end up inside the string. When the bytes come from outside, such as a file or another program, use `decode` from [`utf8`](/encoding/), which checks:

```saqut title="bytes.sqt"
import { decode } from "utf8";

int main() {
    let bytes : byte[] = [72, 105, 255];
    let unchecked : string = bytes as string;
    print(unchecked.byteLength);

    let checked : string = decode(bytes) catch e {
        print(e.message);
        yield "";
    };
    return 0;
}
```

```text output
3
invalid UTF-8 at byte 2
```

## bool to text, and hexadecimal

`as string` also works on a `bool` and gives `true` or `false`. `as<hexadecimal>` writes a whole number in base 16 or reads it; a negative number shows the bits it is stored as.

```saqut title="boolstr.sqt"
int main() {
    let ok : bool = 3 > 2;
    let text : string = "ok: " + (ok as string);
    print(text);
    print(255 as<hexadecimal> string);
    print("7f" as<hexadecimal> int);
    print(-1 as<hexadecimal> string);
    return 0;
}
```

```text output
ok: true
ff
127
ffffffff
```

## Common mistakes

Text that is not exactly a number causes a panic. Spaces and `+` are not accepted:

```saqut title="bad.sqt"
int main() {
    let n : int = "12 apples" as int;
    return 0;
}
```

```text panic
panic: the text is not a valid number at bad.sqt:2:19
```

Not every pair of types can be converted:

```saqut title="nobool.sqt"
int main() {
    let n : int = true as int;
    return 0;
}
```

```text error
nobool.sqt:2:19: error: cannot convert bool to int [InvalidCast]
```

## Exercise

A price is 19.75. Print it rounded to the nearest whole number, then with the fraction dropped.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let price : double = 19.75;
    print(price as<round> int);
    print(price as int);
    return 0;
}
```

```text output
20
19
```

</details>

Next: [if and else](/if-else/).
