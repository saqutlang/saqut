---
title: "Functions"
description: "A function is a named block of statements that takes values and gives a result back."
---

A **function** gives a name to a block of statements so that you can run it from several places.

```saqut title="first.sqt"
int square(x : int) {
    return x * x;
}

int main() {
    print(square(4));
    print(square(7));
    return 0;
}
```

```text output
16
49
```

## Line by line

`int square(x : int)` reads: a function named `square`, taking one `int` called `x`, giving back an `int`.

- `x` is a **parameter**: the name inside the function.
- `square(4)` is a **call**; `4` is the **argument** given to `x`.
- `return` ends the function and hands the result to the caller.

A function that gives nothing back has the type `void`. Functions are written at the top level of a file, not inside one another, and may be written in any order.

## Examples

```saqut title="more.sqt"
void line(symbol : string, count : int) {
    let text : string = "";
    for (let i : int = 0; i < count; i += 1) {
        text += symbol;
    }
    print(text);
}

int max3(a : int, b : int, c : int) {
    if (a >= b && a >= c) {
        return a;
    }
    if (b >= c) {
        return b;
    }
    return c;
}

int main() {
    line("-", 10);
    print(max3(4, 9, 2));
    line("=", 10);
    return 0;
}
```

```text output
----------
9
==========
```

## Changing a parameter

Assigning to a parameter changes only the function's own name:

```saqut title="copy.sqt"
void change(n : int) {
    n = 100;
}

int main() {
    let x : int = 1;
    change(x);
    print(x);
    return 0;
}
```

```text output
1
```

Arrays, structs and class objects are shared, so changes to their **contents** are visible to the caller; see [arrays](/arrays/).

## Same name, different parameters

```saqut title="overload.sqt"
string describe(n : int) {
    return "number " + n.toString();
}

string describe(s : string) {
    return "text " + s;
}

int main() {
    print(describe(5));
    print(describe("five"));
    return 0;
}
```

```text output
number 5
text five
```

The compiler picks the function whose parameter types match exactly.

## Any number of arguments

A last parameter written `...name : T[]` collects the arguments into an array. An existing array is passed with `...` in front of it.

```saqut title="variadic.sqt"
int sum(...numbers : int[]) {
    let total : int = 0;
    for (const n : int in numbers) {
        total += n;
    }
    return total;
}

int main() {
    print(sum());
    print(sum(1, 2, 3));
    let ready : int[] = [4, 5];
    print(sum(...ready));
    return 0;
}
```

```text output
0
6
9
```

## Common mistakes

```saqut title="count.sqt"
int add(a : int, b : int) {
    return a + b;
}

int main() {
    print(add(1));
    return 0;
}
```

```text error
count.sqt:6:11: error: function `add` takes 2 argument(s), found 1 [WrongArgumentCount]
```

Every path of a function with a result has to `return`:

```saqut title="noreturn.sqt"
int sign(n : int) {
    if (n > 0) {
        return 1;
    }
}

int main() {
    return 0;
}
```

```text error
noreturn.sqt:1:1: error: function `sign` must return a value of type int on every path [MissingReturn]
hint: add a `return` at the end of the function
```

## Exercise

Write `isEven`, which says whether a number is even.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
bool isEven(n : int) {
    return n % 2 == 0;
}

int main() {
    print(isEven(8).toString());
    print(isEven(9).toString());
    return 0;
}
```

```text output
true
false
```

</details>

Next: [arrays](/arrays/).
