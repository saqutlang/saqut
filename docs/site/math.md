---
title: "math"
description: "Absolute value, smaller, larger, powers, rounding and square root."
tableOfContents:
  maxHeadingLevel: 4
---

The `math` module has small number functions. It is imported by name.

## Reference

Every name needs an import from `"math"`. Angles are in radians (a full turn is `2 * [`PI`](/math/#pi)`). Functions without another type written take and give `double`.

### abs

```saqut signature
int abs(n : int)
long abs(n : long)
double abs(n : double)
decimal abs(n : decimal)
```

The number without its sign. For the smallest `int` or `long` it overflows: a panic with `--debug`, else the same number.

**Parameters**

- **n** (`int` or `long` or `double` or `decimal`): the number

### min

```saqut signature
int min(a : int, b : int)
long min(a : long, b : long)
double min(a : double, b : double)
decimal min(a : decimal, b : decimal)
```

The smaller of two numbers of the same type.

**Parameters**

- **a** (`int` or `long` or `double` or `decimal`): the first number
- **b** (`int` or `long` or `double` or `decimal`): the second number

### max

```saqut signature
int max(a : int, b : int)
long max(a : long, b : long)
double max(a : double, b : double)
decimal max(a : decimal, b : decimal)
```

The larger of two numbers of the same type.

**Parameters**

- **a** (`int` or `long` or `double` or `decimal`): the first number
- **b** (`int` or `long` or `double` or `decimal`): the second number

### sqrt

```saqut signature
double sqrt(n : double)
```

The square root; NaN for a negative number.

**Parameters**

- **n** (`double`): the number

### pow

```saqut signature
double pow(base : double, exponent : double)
```

`base` to the power `exponent`.

**Parameters**

- **base** (`double`): the number
- **exponent** (`double`): the power

### floor

```saqut signature
long floor(n : double)
```

*In 2.0.0 it returns `double`; from 2.0.1 it returns `long`.*

The next whole number down.

**Parameters**

- **n** (`double`): the number

**Returns**: `long`, the largest whole number not above `n`. A value too large or too small for `long` gives `long.max` or `long.min`, as `as long` does; NaN gives 0.

### ceil

```saqut signature
long ceil(n : double)
```

*In 2.0.0 it returns `double`; from 2.0.1 it returns `long`.*

The next whole number up.

**Parameters**

- **n** (`double`): the number

**Returns**: `long`, the smallest whole number not below `n`. A value too large or too small for `long` gives `long.max` or `long.min`, as `as long` does; NaN gives 0.

### round

```saqut signature
long round(n : double)
```

*In 2.0.0 it returns `double`; from 2.0.1 it returns `long`.*

The nearest whole number; halves go away from zero.

**Parameters**

- **n** (`double`): the number

**Returns**: `long`, the whole number nearest to `n`. A value too large or too small for `long` gives `long.max` or `long.min`, as `as long` does; NaN gives 0.

### PI

```saqut signature
const PI : double = 3.141592653589793
```

The number pi.

### E

```saqut signature
const E : double = 2.718281828459045
```

The base of the natural logarithm.

### sin

```saqut signature
double sin(n : double)
```

Sine of an angle; NaN for an infinity.

**Parameters**

- **n** (`double`): angle in radians

### cos

```saqut signature
double cos(n : double)
```

Cosine of an angle; NaN for an infinity.

**Parameters**

- **n** (`double`): angle in radians

### tan

```saqut signature
double tan(n : double)
```

Tangent of an angle; NaN for an infinity.

**Parameters**

- **n** (`double`): angle in radians

### asin

```saqut signature
double asin(n : double)
```

The angle whose sine is `n`, from -PI/2 to PI/2; NaN outside -1 to 1.

**Parameters**

- **n** (`double`): the number

### acos

```saqut signature
double acos(n : double)
```

The angle whose cosine is `n`, from 0 to PI; NaN outside -1 to 1.

**Parameters**

- **n** (`double`): the number

### atan

```saqut signature
double atan(n : double)
```

The angle whose tangent is `n`, from -PI/2 to PI/2.

**Parameters**

- **n** (`double`): the number

### atan2

```saqut signature
double atan2(y : double, x : double)
```

The angle of the point `(x, y)`, from -PI to PI. `y` comes first.

**Parameters**

- **y** (`double`): vertical part
- **x** (`double`): horizontal part

### sinh

```saqut signature
double sinh(n : double)
```

Hyperbolic sine.

**Parameters**

- **n** (`double`): the number

### cosh

```saqut signature
double cosh(n : double)
```

Hyperbolic cosine.

**Parameters**

- **n** (`double`): the number

### tanh

```saqut signature
double tanh(n : double)
```

Hyperbolic tangent.

**Parameters**

- **n** (`double`): the number

### exp

```saqut signature
double exp(n : double)
```

`E` to the power `n`.

**Parameters**

- **n** (`double`): the number

### log

```saqut signature
double log(n : double)
```

The natural logarithm; -INFINITY for 0, NaN for a negative number.

**Parameters**

- **n** (`double`): the number

### log2

```saqut signature
double log2(n : double)
```

The logarithm to base 2; -INFINITY for 0, NaN for a negative number.

**Parameters**

- **n** (`double`): the number

### log10

```saqut signature
double log10(n : double)
```

The logarithm to base 10; -INFINITY for 0, NaN for a negative number.

**Parameters**

- **n** (`double`): the number

### log1p

```saqut signature
double log1p(n : double)
```

`log(1 + n)`, precise also when `n` is close to 0.

**Parameters**

- **n** (`double`): the number

### expm1

```saqut signature
double expm1(n : double)
```

`exp(n) - 1`, precise also when `n` is close to 0.

**Parameters**

- **n** (`double`): the number

### cbrt

```saqut signature
double cbrt(n : double)
```

The cube root, also of a negative number.

**Parameters**

- **n** (`double`): the number

### hypot

```saqut signature
double hypot(a : double, b : double)
```

`sqrt(a*a + b*b)` without overflow in between.

**Parameters**

- **a** (`double`): one side
- **b** (`double`): other side

### trunc

```saqut signature
double trunc(n : double)
```

The whole part: the fraction is cut off. The result stays a `double`; `n as long` cuts too and gives a `long`.

**Parameters**

- **n** (`double`): the number

### fract

```saqut signature
double fract(n : double)
```

The fraction, with the sign of `n`; `fract(-1.25)` is -0.25.

**Parameters**

- **n** (`double`): the number

### sign

```saqut signature
int sign(n : int)
long sign(n : long)
double sign(n : double)
decimal sign(n : decimal)
```

-1, 0 or 1 for a negative, zero or positive number. A `double` gives -1.0 or 1.0; zero and NaN come back unchanged.

**Parameters**

- **n** (`int` or `long` or `double` or `decimal`): the number

### mod

```saqut signature
int mod(a : int, b : int)
long mod(a : long, b : long)
double mod(a : double, b : double)
```

The remainder of division rounded down; it has the sign of `b`: `mod(-7, 3)` is 2, while `-7 % 3` is -1.

**Parameters**

- **a** (`int` or `long` or `double`): the number divided
- **b** (`int` or `long` or `double`): the divisor

**Errors**: A zero divisor panics for `int` and `long`; `double` gives NaN.

### clamp

```saqut signature
int clamp(
    value : int,
    low : int,
    high : int
)
long clamp(
    value : long,
    low : long,
    high : long
)
double clamp(
    value : double,
    low : double,
    high : double
)
decimal clamp(
    value : decimal,
    low : decimal,
    high : decimal
)
```

`value`, kept between `low` and `high`. A NaN stays NaN.

**Parameters**

- **value** (`int` or `long` or `double` or `decimal`): the number
- **low** (`int` or `long` or `double` or `decimal`): lower limit
- **high** (`int` or `long` or `double` or `decimal`): upper limit

**Errors**: Panics if `low` is greater than `high`.

### lerp

```saqut signature
double lerp(
    a : double,
    b : double,
    t : double
)
```

The point between `a` and `b`: `t` 0 gives `a`, 1 gives `b`. `t` is not limited.

**Parameters**

- **a** (`double`): start
- **b** (`double`): end
- **t** (`double`): how far

### toRadians

```saqut signature
double toRadians(degrees : double)
```

Degrees to radians.

**Parameters**

- **degrees** (`double`): angle in degrees

### toDegrees

```saqut signature
double toDegrees(radians : double)
```

Radians to degrees.

**Parameters**

- **radians** (`double`): angle in radians

### isNaN

```saqut signature
bool isNaN(n : double)
```

Says whether `n` is NaN ("not a number"); `==` never finds that.

**Parameters**

- **n** (`double`): the number

### isInfinite

```saqut signature
bool isInfinite(n : double)
```

Says whether `n` is `INFINITY` or `-INFINITY`.

**Parameters**

- **n** (`double`): the number

### isFinite

```saqut signature
bool isFinite(n : double)
```

Says whether `n` is neither infinite nor NaN.

**Parameters**

- **n** (`double`): the number

### INFINITY

```saqut signature
const INFINITY : double = 1.0 / 0.0
```

Larger than every number.

### NAN

```saqut signature
const NAN : double = 0.0 / 0.0
```

"Not a number"; equal to nothing, itself included.

### INT_MIN

```saqut signature
const INT_MIN : int = -2147483648
```

The smallest `int`.

### INT_MAX

```saqut signature
const INT_MAX : int = 2147483647
```

The largest `int`.

### LONG_MIN

```saqut signature
const LONG_MIN : long = -9223372036854775808
```

The smallest `long`.

### LONG_MAX

```saqut signature
const LONG_MAX : long = 9223372036854775807
```

The largest `long`.

### DOUBLE_MAX

```saqut signature
const DOUBLE_MAX : double =
    1.7976931348623157e308
```

The largest finite `double`.

### DOUBLE_EPSILON

```saqut signature
const DOUBLE_EPSILON : double =
    2.220446049250313e-16
```

The distance from 1.0 to the next larger `double`.

### gcd

```saqut signature
int gcd(a : int, b : int)
long gcd(a : long, b : long)
```

The greatest common divisor, never negative; `gcd(0, 0)` is 0.

**Parameters**

- **a** (`int` or `long`): the first number
- **b** (`int` or `long`): the second number

### lcm

```saqut signature
int lcm(a : int, b : int)
long lcm(a : long, b : long)
```

The least common multiple, never negative; 0 if one of them is 0. A result that does not fit panics with `--debug`, else it wraps.

**Parameters**

- **a** (`int` or `long`): the first number
- **b** (`int` or `long`): the second number

### countOnes

```saqut signature
int countOnes(value : uint)
int countOnes(value : ulong)
```

How many bits are 1.

**Parameters**

- **value** (`uint` or `ulong`): the number

### leadingZeros

```saqut signature
int leadingZeros(value : uint)
int leadingZeros(value : ulong)
```

The 0 bits above the highest 1; the width of the type for 0.

**Parameters**

- **value** (`uint` or `ulong`): the number

### trailingZeros

```saqut signature
int trailingZeros(value : uint)
int trailingZeros(value : ulong)
```

The 0 bits below the lowest 1; the width of the type for 0.

**Parameters**

- **value** (`uint` or `ulong`): the number

### rotateLeft

```saqut signature
uint rotateLeft(value : uint, count : int)
ulong rotateLeft(value : ulong, count : int)
```

Moves the bits up; those that fall out come back below.

**Parameters**

- **value** (`uint` or `ulong`): the bits
- **count** (`int`): how many places; a negative one turns the other way

### rotateRight

```saqut signature
uint rotateRight(value : uint, count : int)
ulong rotateRight(
    value : ulong,
    count : int
)
```

Moves the bits down; those that fall out come back above.

**Parameters**

- **value** (`uint` or `ulong`): the bits
- **count** (`int`): how many places; a negative one turns the other way

### bitsOf

```saqut signature
ulong bitsOf(value : double)
```

The 64 bits of a `double` as a `ulong`.

**Parameters**

- **value** (`double`): the number

### fromBits

```saqut signature
double fromBits(bits : ulong)
```

The `double` with these bits.

**Parameters**

- **bits** (`ulong`): the bits

## First example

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

*In 2.0.0 these three return `double`; from 2.0.1 they return `long`.*

`floor`, `ceil` and `round` give a `long`; write `floor(x) as int` for an `int`. `trunc` cuts the fraction and stays a `double`; `x as long` cuts too and gives a `long`.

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
