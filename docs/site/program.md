---
title: "What Is a Program"
description: "A program is a list of instructions the computer carries out in order."
---

A program is a list of instructions that the computer carries out one after another. You write the list as text in a file whose name ends in `.sqt`.

```saqut title="first.sqt"
// This line is a comment. The computer skips it.
int main() {
    print("Good morning");
    print("Have a nice day");
    return 0;
}
```

```text output
Good morning
Have a nice day
```

## Line by line

- `// ...` is a **comment**: a note for people reading the code.
- `int main()` is the **function** where the program starts. A function is a named group of instructions.
- `{` and `}` mark where the group begins and ends.
- `print("Good morning");` is a **statement**, one instruction. It writes a line on the screen.
- `;` ends a statement.
- `return 0;` ends the program and reports that it finished without a problem.

## How the computer reads it

The computer first reads the whole file and checks it. This step is called **compiling**, and the part of saQut that does it is the **compiler**. If the compiler finds a mistake, nothing runs. If there is none, the statements inside `main` run from top to bottom.

To run a file, type this in a terminal:

```sh
saqut run first.sqt
```

## Common mistakes

A missing `;`:

```saqut title="semi.sqt"
int main() {
    print("Good morning")
    return 0;
}
```

```text error
semi.sqt:2:26: error: `;` expected (end of statement), found: `return` [ExpectedSemicolon]
  hint: add `;` at the end of the statement
```

`semi.sqt:2:26` means line 2, column 26 of the file `semi.sqt`.

A statement outside a function:

```saqut title="loose.sqt"
print("Good morning");
```

```text error
loose.sqt:1:1: error: top-level code is not allowed: put the code in main [TopLevelCode]
  hint: only declarations (function, struct, class, enum, let, const, import) can be written at the top of a file
loose.sqt:1:1: error: no main function: define `int main() { ... }` [MissingMain]
```

## Exercise

Write a program that prints `one`, `two` and `three` on three lines.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    print("one");
    print("two");
    print("three");
    return 0;
}
```

```text output
one
two
three
```

</details>

Next: [variables and constants](/variables/).
