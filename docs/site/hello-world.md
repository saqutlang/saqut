---
title: First Program
description: Write, run and change a first saQut program.
---

Create a file called `hello.sqt`:

```saqut title="hello.sqt"
int main() {
    print("Hello, saQut");
    return 0;
}
```

```text output
Hello, saQut
```

Run it:

```sh
saqut run hello.sqt
```

## The parts

- `int main()` is where the program starts. Every program needs a `main`; code cannot stand outside a function.
- `print` writes one line. It accepts texts, numbers, `bool`, enum values and arrays of these.
- `return 0;` ends the program with exit code 0. `void main()` is also allowed, without a `return` value.
- Statements end with `;`, and blocks are written in `{ }`.

## Variables and a loop

A variable is declared with `let` or `const`, a name and a value. Its type, the kind of value it holds, is written after the name. Here `0` and `5` show that they are whole numbers, so the type is left out. See [variables](/variables/).

```saqut title="sum.sqt"
int main() {
    const limit = 5;
    let total = 0;
    for (let i = 1; i <= limit; i += 1) {
        total += i;
    }
    print(total);
    return 0;
}
```

```text output
15
```

## Printing other types

`print` also takes decimal numbers, `bool` and arrays. To join a value to a text, call `toString()`:

```saqut title="values.sqt"
void main() {
    let ratio = 0.5;
    let ready = true;
    let numbers : int[] = [1, 2, 3];
    print(ratio);
    print(ready);
    print(numbers);
    print("ratio=" + ratio.toString());
}
```

```text output
0.5
true
[1, 2, 3]
ratio=0.5
```

## When the compiler rejects a program

Types do not change on their own. This program assigns text to an `int`:

```saqut title="wrong.sqt"
int main() {
    let count : int = "three";
    return 0;
}
```

```text error
wrong.sqt:2:23: error: cannot initialize int variable `count` with string [TypeMismatch]
  hint: convert explicitly with `as`
```

Nothing runs. The message gives the file, line and column, and often a hint.

## When a running program panics

Some mistakes are only visible while the program runs:

```saqut title="outside.sqt"
int main() {
    let numbers : int[] = [1, 2, 3];
    let i = 3;
    print(numbers[i]);
    return 0;
}
```

```text panic
panic: array index out of bounds at outside.sqt:4:11
```

A panic ends the program with exit code 101. It cannot be caught.

Next: [what is a program](/program/). If you already know Java, C#, JavaScript or Go, read [coming from another language](/coming-from/). [What is saQut](/what-is-saqut/) lists the parts of the language and their status.
