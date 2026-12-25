---
title: "math"
description: "Absolute value, smaller, larger, powers, rounding and square root."
---

The `math` module has small number functions. It is imported by name.

```saqut title="first.sqt"
import { abs, min, max, sqrt } from "math";

int main() {
    print(abs(-5));
    print(min(3, 9));
    print(max(3, 9));
    print(sqrt(16.0).toString());
    return 0;
}
```

```text output
5
3
9
4
```

| Signature | What it gives |
|---|---|
| `abs(n)` for `int`, `long`, `double` | the value without its sign |
| `min(a, b)` for `int`, `long`, `double` | the smaller one |
| `max(a, b)` for `int`, `long`, `double` | the larger one |
| `double sqrt(n : double)` | the square root; the result is not a number (NaN) for a negative number |
| `double pow(base : double, exponent : double)` | `base` to the power `exponent` |
| `double floor(n : double)` | the next whole number down |
| `double ceil(n : double)` | the next whole number up |
| `double round(n : double)` | the nearest whole number; halves go away from zero |
| `PI`, `E` | the two constants, as `double` |

Both arguments of `min` and `max` have the same type.

```saqut title="types.sqt"
import { abs, max } from "math";

int main() {
    let big : long = -5000000000;
    print(abs(big).toString());
    print(max(1.5, 2.5).toString());
    return 0;
}
```

```text output
5000000000
2.5
```

## Powers, rounding and constants

```saqut title="round.sqt"
import { pow, floor, ceil, round, PI } from "math";

int main() {
    print(pow(2.0, 10.0).toString());
    print(floor(2.5).toString());
    print(ceil(2.5).toString());
    print(round(2.5).toString());
    print(round(-2.5).toString());

    let radius = 2.0;
    print((PI * pow(radius, 2.0)).toString());
    return 0;
}
```

```text output
1024
2
3
3
-3
12.566370614359172
```

## The one value without an answer

The smallest `int` has no positive counterpart, so `abs` cannot give it one. The result wraps back to the same number; with `--debug` the program panics instead:

```saqut title="over.sqt"
import { abs } from "math";

int main() {
    print(abs(int.min));
    return 0;
}
```

```text output
-2147483648
```

## More functions

The same module has the other usual functions. They take and give `double` unless the table says otherwise; angles are in **radians** (a full turn is `2 * PI`).

| Signature | What it gives |
|---|---|
| `sin`, `cos`, `tan`, `asin`, `acos`, `atan` `(n)` | trigonometry and its inverses |
| `atan2(y, x)` | the angle of the point `(x, y)` |
| `sinh`, `cosh`, `tanh` `(n)` | hyperbolic functions |
| `toRadians(degrees)`, `toDegrees(radians)` | change the unit of an angle |
| `exp(n)`, `log(n)`, `log2(n)`, `log10(n)` | `E` to the power `n`; logarithms |
| `log1p(n)`, `expm1(n)` | `log(1 + n)` and `exp(n) - 1`, precise for small `n` |
| `cbrt(n)`, `hypot(a, b)` | cube root; length of the long side of a right triangle |
| `trunc(n)`, `fract(n)` | the whole part and the fraction part |
| `lerp(a, b, t)` | the point between `a` and `b`; `t` 0 gives `a`, 1 gives `b` |

```saqut title="math.sqt"
import { sin, cos, tan, asin, acos, atan, atan2, sinh, cosh, tanh, PI } from "math";
import { exp, log, log2, log10, log1p, expm1, cbrt, hypot, trunc, fract, lerp, toRadians, toDegrees } from "math";

int main() {
    print(sin(PI / 2.0).toString());
    print(cos(0.0).toString());
    print(tan(0.0).toString());
    print(asin(1.0).toString());
    print(acos(1.0).toString());
    print(atan(1.0).toString());
    print(atan2(1.0, 1.0).toString());
    print((sinh(0.0) + cosh(0.0) + tanh(0.0)).toString());
    print(exp(1.0).toString());
    print(log(1.0).toString());
    print(log2(8.0).toString());
    print(log10(1000.0).toString());
    print(log1p(0.0).toString());
    print(expm1(0.0).toString());
    print(cbrt(27.0).toString());
    print(hypot(3.0, 4.0).toString());
    print(trunc(-2.7).toString());
    print(fract(2.75).toString());
    print(lerp(10.0, 20.0, 0.25).toString());
    print(toRadians(180.0).toString());
    print(toDegrees(PI).toString());
    return 0;
}
```

```text output
1
1
0
1.5707963267948966
0
0.7853981633974483
0.7853981633974483
1
2.718281828459045
0
3
3
0
0
3.0000000000000004
5
-2
0.75
12.5
3.141592653589793
180
```

Calculations with `double` are not exact; the cube root of 27 above is one example.

## Whole numbers, bits and limits

| Signature | What it gives |
|---|---|
| `sign(n)` for `int`, `long`, `double`, `decimal` | -1, 0 or 1 |
| `mod(a, b)` for `int`, `long`, `double` | the remainder that is never negative for a positive `b`; `%` keeps the sign of `a` |
| `clamp(value, low, high)` for `int`, `long`, `double`, `decimal` | the value, kept between the limits |
| `gcd(a, b)`, `lcm(a, b)` for `int`, `long` | greatest common divisor, least common multiple |
| `countOnes`, `leadingZeros`, `trailingZeros` `(value)` for `uint`, `ulong` | counts of bits |
| `rotateLeft`, `rotateRight` `(value, count)` for `uint`, `ulong` | bits moved round |
| `isNaN`, `isInfinite`, `isFinite` `(n : double)` | what kind of number it is |
| `ulong bitsOf(double)`, `double fromBits(ulong)` | the 64 bits of a `double` and back |
| `INFINITY`, `NAN` | `double` constants |
| `INT_MIN`, `INT_MAX`, `LONG_MIN`, `LONG_MAX`, `DOUBLE_MAX`, `DOUBLE_EPSILON` | limits of the types |

`abs`, `min` and `max` also work for `decimal`.

```saqut title="ints.sqt"
import { sign, mod, clamp, gcd, lcm, countOnes, leadingZeros, trailingZeros, rotateLeft, rotateRight, isNaN, isInfinite, isFinite, bitsOf, fromBits, sqrt } from "math";
import { INFINITY, NAN, INT_MIN, INT_MAX, LONG_MIN, LONG_MAX, DOUBLE_MAX, DOUBLE_EPSILON } from "math";

int main() {
    print(sign(-9));
    print(mod(-7, 3));
    print(-7 % 3);
    print(clamp(15, 0, 10));
    print(gcd(12, 18));
    print(lcm(4, 6));
    let bits : uint = 8;
    print(countOnes(bits));
    print(leadingZeros(bits));
    print(trailingZeros(bits));
    print(rotateLeft(bits, 30).toString());
    print(rotateRight(bits, 4).toString());
    print(isNaN(sqrt(-1.0)).toString());
    print(isInfinite(INFINITY).toString());
    print(isFinite(NAN).toString());
    print(bitsOf(1.0).toString());
    print(fromBits(bitsOf(2.5)).toString());
    print(INT_MIN);
    print(INT_MAX);
    print(LONG_MIN.toString());
    print(LONG_MAX.toString());
    print(DOUBLE_MAX.toString());
    print(DOUBLE_EPSILON.toString());
    return 0;
}
```

```text output
-1
2
-1
10
6
12
1
28
3
2
2147483648
true
true
false
4607182418800017408
2.5
-2147483648
2147483647
-9223372036854775808
9223372036854775807
1.7976931348623157e+308
2.220446049250313e-16
```

```saqut title="decmath.sqt"
import { abs, min, max, sign, clamp } from "math";

int main() {
    let a : decimal = -2.5;
    let b : decimal = 1.5;
    print(abs(a).toString());
    print(min(a, b).toString());
    print(max(a, b).toString());
    print(sign(a).toString());
    print(clamp(a, -1.0 as decimal, 1.0 as decimal).toString());
    return 0;
}
```

```text output
2.5
-2.5
1.5
-1
-1
```
