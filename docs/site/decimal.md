---
title: "decimal"
description: "decimal holds fractional numbers exactly, for money and other amounts that must not drift."
---

`decimal` is a number type for amounts that must be exact, such as money.

```saqut title="first.sqt"
int main() {
    let price : decimal = 19.90;
    let total : decimal = price * (3 as decimal);
    print(total.toString());
    return 0;
}
```

```text output
59.7
```

## Line by line

- `let price : decimal = 19.90;` reads `19.90` exactly, because a `decimal` is expected.
- `3 as decimal` turns the whole number into a `decimal`; the two types do not mix on their own.
- `print` does not take a `decimal`, so call `toString()`.

## Why not double

A `double` stores most decimal fractions only approximately, and the small errors add up. A `decimal` stores the digits you wrote:

```saqut title="drift.sqt"
int main() {
    let a : double = 0.1;
    let b : double = 0.2;
    print((a + b).toString());

    let x : decimal = 0.1;
    let y : decimal = 0.2;
    print((x + y).toString());
    return 0;
}
```

```text output
0.30000000000000004
0.3
```

## Limits

A `decimal` has 18 digits after the point and reaches about 1.7 × 10^20 in both directions.

## Constants

A number with a point is a `decimal` when a `decimal` is expected, and it is read digit by digit. Elsewhere it is a `double`. More than 18 digits after the point or a value out of range is a compile error. An exponent works too: `let x : decimal = 1e3;`. A whole number may be written without a point, also one too large for `ulong`.

## Division cuts

`*` and `/` drop everything after the 18th digit; they do not round:

```saqut title="div.sqt"
int main() {
    let one : decimal = 1;
    let three : decimal = 3;
    let third : decimal = one / three;
    print(third.toString());
    print((third * three).toString());
    return 0;
}
```

```text output
0.333333333333333333
0.999999999999999999
```

## Conversion

`decimal` does not mix with other number types; use `as`:

```saqut title="conv.sqt"
int main() {
    let count : int = 7;
    let d : decimal = count as decimal;
    print(d.toString());

    let measured : double = 0.1;
    print((measured as decimal).toString());

    let price : decimal = 19.75;
    print(price as int);
    print(price as<round> int);
    return 0;
}
```

```text output
7
0.1
19
20
```

`double as decimal` takes the number as it is normally printed. NaN, infinity or a value that does not fit panics.

## Rounding

```saqut title="round.sqt"
int main() {
    let tax : decimal = 3.4567;
    print(tax.round(2).toString());
    print(tax.round().toString());
    print(tax.floor().toString());
    print(tax.ceil().toString());
    return 0;
}
```

```text output
3.46
3
3
4
```

## Reading from text

`decimal.parse` returns a [`Result`](/errors/). `text as decimal` panics on invalid text.

```saqut title="parse.sqt"
int main() {
    let amount : decimal = decimal.parse("12.50") ?? 0;
    print(amount.toString());
    let bad : decimal = decimal.parse("12,50") ?? 0;
    print(bad.toString());
    return 0;
}
```

```text output
12.5
0
```

`abs`, `min` and `max` for `decimal` are in the `math` module.

## An invoice

1000 lines with 20 % tax. The tax of each line is rounded to cents with `round(2)`. The last line shows the same net total computed with `double`, which drifts:

```saqut title="invoice.sqt"
struct Line {
    name : string;
    quantity : int;
    unitPrice : decimal;
}

const VAT_RATE : decimal = 0.20;

decimal net(line : Line) {
    return line.unitPrice * (line.quantity as decimal);
}

int main() {
    let lines : Line[] = [];
    for (let i : int = 0; i < 1000; i += 1) {
        lines.push({name = "item " + i.toString(), quantity = i % 7 + 1, unitPrice = 19.90});
    }

    let netTotal : decimal = 0;
    let taxTotal : decimal = 0;
    for (const line : Line in lines) {
        const amount : decimal = net(line);
        netTotal += amount;
        taxTotal += (amount * VAT_RATE).round(2);
    }

    let inDouble : double = 0.0;
    for (const line : Line in lines) {
        inDouble += 19.90 * (line.quantity as double);
    }

    print("lines: " + lines.length.toString());
    print("net:   " + netTotal.toString());
    print("VAT:   " + taxTotal.toString());
    print("gross: " + (netTotal + taxTotal).toString());
    print("net in double: " + inDouble.toString());
    return 0;
}
```

```text output
lines: 1000
net:   79540.3
VAT:   15908.06
gross: 95448.36
net in double: 79540.30000000019
```

## With threads

Money often has to pass between [threads](/threads/). A [channel](/channels/) can carry a `decimal`, and a [mutex or an atomic](/locks/) can protect one:

```saqut title="threads.sqt"
void pay(prices : channel<decimal>, total : mutex<decimal>, count : atomic<decimal>) {
    lock (total as sum) {
        sum += 19.90;
    }
    count.add(1);
    prices.send(19.90);
}

int main() {
    let prices : channel<decimal> = channel<decimal>(1);
    let total : mutex<decimal> = mutex<decimal>(0.0);
    let count : atomic<decimal> = atomic<decimal>(0.0);
    spawn pay(prices, total, count);
    let price : decimal = prices.receive() ?? 0.0;
    print(price);
    lock (total as sum) {
        print(sum);
    }
    print(count.get());
    return 0;
}
```

```text output
19.9
19.9
1
```

## Errors

Overflow and division by zero always panic. A wrong amount of money must not go unnoticed, so `decimal` never wraps.

```saqut title="over.sqt"
int main() {
    let big : decimal = 100000000000000000000;
    let twice : decimal = big + big;
    print(twice.toString());
    return 0;
}
```

```text panic
panic: decimal overflow at over.sqt:3:27
```

```saqut title="mixed.sqt"
int main() {
    let price : decimal = 19.90;
    let count : int = 3;
    let total : decimal = price * count;
    return 0;
}
```

```text error
mixed.sqt:4:27: error: operator `*` needs operands of the same type, found decimal and int [TypeMismatch]
hint: convert one side explicitly with `as`
```
