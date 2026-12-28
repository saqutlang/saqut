---
title: "Errors"
description: "Expected failures are returned as Result values; mistakes in the program panic."
---

saQut has two kinds of failure. A failure you **expect** (bad input, a division by zero you can foresee) is returned as a value of type **`Result<T>`**: either a `T` or an error. A **mistake** in the program (an index outside an array) stops with a **panic**.

```saqut title="first.sqt"
Result<int> divide(a : int, b : int) {
    if (b == 0) {
        return Error("cannot divide by zero");
    }
    return a / b;
}

int main() {
    let good : int = divide(10, 2) catch e {
        print(e.message);
        yield 0;
    };
    print(good);

    let bad : int = divide(1, 0) catch e {
        print(e.message);
        yield 0;
    };
    print(bad);
    return 0;
}
```

```text output
5
cannot divide by zero
0
```

## Line by line

- `Result<int>` says the function gives an `int` or fails.
- `return Error("...")` is the failure; a plain `return` is success.
- `catch e { ... }` runs when there was an error. `e.message` is its text, and `yield` gives the value to use instead.

## Passing an error up

`?` after a call takes the value on success, and on failure returns the error from the current function at once. That function must itself return a `Result`. When you only need a fallback, use `??`.

```saqut title="pass.sqt"
Result<int> parseAge(text : string) {
    let age : int = int.parse(text)?;
    if (age < 0) {
        return Error("age cannot be negative");
    }
    return age;
}

Result<int> ageInMonths(text : string) {
    let age : int = parseAge(text)?;
    return age * 12;
}

int main() {
    print(ageInMonths("3") ?? -1);
    print(ageInMonths("-3") ?? -1);
    let months : int = ageInMonths("abc") catch e {
        print(e.message);
        yield 0;
    };
    print(months);
    return 0;
}
```

```text output
36
-1
the text is not a valid number
0
```

`int.parse(text)` is the safe way to read a number; `long`, `uint`, `ulong`, `byte`, `double` and `decimal` have it too.

## When there is no value: Result<void>

Some functions can fail but have nothing to give back, for example [writing a file](/fs/). Their type is `Result<void>`: `return;` is success. `?` passes the failure up, and `catch` handles it as a statement.

```saqut title="void.sqt"
Result<void> check(age : int) {
    if (age < 0) {
        return Error("age cannot be negative");
    }
    return;
}

int main() {
    check(5) catch e {
        print(e.message);
    };
    check(-1) catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
age cannot be negative
```

## What an Error knows

An `Error` carries more than its text. The extra fields help your program decide what to do, and help you find where the failure started.

| Field | Type | What it holds |
|---|---|---|
| `message` | `string` | what went wrong |
| `type` | `ErrorType` | the kind of failure |
| `code` | `string` | the code from the system or a library, such as `"ENOENT"`; `""` when there is none |
| `cause` | `opt<Error>` | the error that was wrapped, if any |
| `stack` | `string` | the path of the error: where it was made, then every `?` it passed |

`ErrorType` is an [enum](/enums/) with the values `Other`, `NotFound`, `AlreadyExists`, `PermissionDenied`, `TimedOut`, `Closed`, `ConnectionFailed`, `InvalidData`, `InvalidArgument`, `Unsupported` and `LimitReached`. The errors of the standard library fill in the type, so you can choose by kind instead of reading the message.

The standard library chooses the kind by one rule:

| Kind | Meaning |
|---|---|
| `InvalidArgument` | the value you gave is wrong |
| `InvalidData` | the data that was read is damaged |
| `NotFound` | what was looked for is not there |
| `Unsupported` | it cannot be done here |
| `LimitReached` | a limit was passed |
| `Other` | none of the above |

The other names say what they are. When the operating system reports the failure, its reason decides the kind.

```saqut title="kind.sqt"
import { readFile } from "fs";

int main() {
    let data : byte[] = readFile("settings.txt") catch e {
        print(e.message);
        print(e.type);
        print(e.code);
        if (e.type == ErrorType.NotFound) {
            print("using the defaults");
        }
        yield [];
    };
    return 0;
}
```

```text output
readFile "settings.txt": No such file or directory
NotFound
ENOENT
using the defaults
```

`ErrorType` is built in, like `Error`: you do not import it, and you cannot give your own type that name.

### Making an error

| Form | Result |
|---|---|
| `Error("message")` | the type is `ErrorType.Other` |
| `Error("message", ErrorType.NotFound)` | with a type |
| `Error("message", ErrorType.NotFound, "code")` | with a type and a code |
| `Error("message", cause)` | wraps another error and takes its type and code |

Wrapping adds what you were doing, and keeps the first error in `cause`:

```saqut title="why.sqt"
Result<int> port(text : string) {
    let number : int = int.parse(text)?;
    if (number > 65535) {
        return Error("port out of range", ErrorType.InvalidArgument, "E_PORT");
    }
    return number;
}

Result<int> settings() {
    let value : int = port("99999") catch e {
        return Error("reading the settings", e);
    };
    return value;
}

Result<int> start() {
    let value : int = settings()?;
    return value;
}

int main() {
    start() catch e {
        print(e.message);
        print(e.type);
        print(e.code);
        print(e.stack);
        let cause : Error = e.cause ?? Error("none");
        print(cause.message);
        print(cause.stack);
    };
    return 0;
}
```

```text output
reading the settings
InvalidArgument
E_PORT
settings (why.sqt:11:16)
start (why.sqt:17:23)
port out of range
port (why.sqt:4:16)
```

`stack` is not the list of all running functions. It has only the places this error went through, each as `function (file:line:column)`. After 32 places the rest are not written, and a last line says how many were left out. No `--debug` is needed for `cause` or `stack`.

## Ignoring a Result

A call whose `Result` nobody looks at is allowed, but the failure is lost. This program prints `done` although `save` failed:

```saqut title="warn.sqt"
Result<void> save(age : int) {
    if (age < 0) {
        return Error("age cannot be negative");
    }
    return;
}

int main() {
    save(-1);
    print("done");
    return 0;
}
```

```text output
done
```

`saqut check`, `saqut build` and the editor warn about it. From 2.0.1, `saqut run` does not: it shows only what the program prints, its panics and errors. In 2.0.0 `run` printed the warning too. This is what `check` says:

```text
warn.sqt:9:5: warning: the `Result<void>` of this call is ignored: a failure would go unnoticed [IgnoredResult]
  hint: handle the failure with `save(...) catch e { ... };` (`?` needs a function that returns a Result)
```

A warning does not stop the program. Handle the error with `catch`, `?` or `??`.

## catch and else as statements

You saw `catch` used as a statement above: `save(-1) catch e { ... };`. The block needs no `yield`, and a success value is dropped. The same works with `else` for a call that gives an [optional](/optional/): the block runs when there is no value.

```saqut title="elsestmt.sqt"
int main() {
    let numbers : int[] = [4];
    numbers.pop() else {
        print("nothing to remove");
    };
    numbers.pop() else {
        print("nothing to remove");
    };
    print("go on");
    return 0;
}
```

```text output
nothing to remove
go on
```

`else` is only for optional values; for a `Result` use `catch`.

## Cleaning up: defer

*New in 2.0.1.*

Some things must happen when you are done, however you get there: close a connection, remove a temporary file, write one last line. With `?` and `return` a function has many ways out, and it is easy to forget one. `defer` writes the cleanup once, right where the thing starts.

```saqut title="defer.sqt"
Result<void> save(age : int) {
    print("open");
    defer print("close");
    if (age < 0) {
        return Error("age cannot be negative");
    }
    print("saved");
    return;
}

int main() {
    save(7) catch e { print(e.message); };
    save(-1) catch e { print(e.message); };
    return 0;
}
```

```text output
open
saved
close
open
close
age cannot be negative
```

`defer` takes one call, or a block: `defer file.close();` or `defer { ... }`. The work is not done at that line. It is done later, when the block around it is left.

- **The block, not the function.** A `defer` inside an `if` runs when the `if` ends. A `defer` inside a loop runs at the end of every round.
- **Last written, first run.** What you opened last is closed first.
- **Only if it was reached.** A `return` above a `defer` leaves without it.
- **Variables are read when it runs**, not when the line is passed. The value of a `return` is taken before any `defer` runs.

```saqut title="deferloop.sqt"
int main() {
    let status : string = "started";
    defer print("main: " + status);
    for (let i : int = 0; i < 2; i += 1) {
        defer print("end of round " + i.toString());
        defer {
            print("second thing");
        }
        print("round " + i.toString());
    }
    status = "finished";
    return 0;
}
```

```text output
round 0
second thing
end of round 0
round 1
second thing
end of round 1
main: finished
```

A `defer` block runs to its end: `return`, `break`, `continue`, `yield` and `?` cannot leave it (a loop of its own may use `break`), and a `defer` cannot be written inside another one or inside `lock`. Handle a failure in the block with `catch` or `??`. A variable a `defer` reads cannot be given to another thread while the `defer` is waiting: send a `copy`.

### defer and panic

A panic runs the `defer`s that were reached, in the function that panicked and in the functions that called it, latest first. The panic message is written before them.

```saqut title="deferpanic.sqt"
void read(numbers : int[]) {
    defer print("read is over");
    print(numbers[5]);
}

int main() {
    defer print("main is over");
    read([1, 2]);
    return 0;
}
```

```text panic
panic: array index out of bounds at deferpanic.sqt:3:11
```

After the message, the two `defer` lines are printed:

```text
read is over
main is over
```

What `defer` does **not** promise:

- `exit()`, Ctrl-C and being killed end the program at once: nothing runs.
- A stack overflow leaves no room to run anything: no `defer` runs.
- A panic in a thread runs only that thread's `defer`s. When `main` panics, the other threads stop where they are.
- During a panic a `defer` may wait for another thread (a channel, a lock, `sleep`) for two seconds in all. After that the rest is skipped and a line says so.
- A second panic inside a `defer` is written too, and the remaining ones still run.

## panic

A panic cannot be caught; there is no `try`. In `main` it ends the program with exit code 101. In a thread started with [`spawn`](/spawn/) it ends only that thread. Prevent it by checking first. The whole list is in [what stops when](/what-stops-when/).

```saqut title="panic.sqt"
int main() {
    let numbers : int[] = [];
    print(numbers[0]);
    return 0;
}
```

```text panic
panic: array index out of bounds at panic.sqt:3:11
```

## Common mistakes

Using a `Result` as if it were the value:

```saqut title="ignore.sqt"
Result<int> one() {
    return 1;
}

int main() {
    let n : int = one();
    return 0;
}
```

```text error
ignore.sqt:6:19: error: cannot initialize int variable `n` with Result<int> [TypeMismatch]
  hint: convert explicitly with `as`
```

Using `?` in a function that cannot return an error, such as `main`:

```saqut title="question.sqt"
int main() {
    let n : int = int.parse("5")?;
    print(n);
    return 0;
}
```

```text error
question.sqt:2:19: error: `?` passes the failure up, so `main` must return a Result [ReturnTypeMismatch]
  hint: handle it here with `catch e { ... }` or `??`
```

The usual shape of a program that needs `?`: put the work in a function that returns a `Result`, and let `main` call it once with `catch`.

```saqut title="shape.sqt"
Result<void> run() {
    let n : int = int.parse("5")?;
    print(n);
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
5
```

## Exercise

Add the numbers in `["4", "x", "6"]`, counting texts that are not numbers as 0.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let texts : string[] = ["4", "x", "6"];
    let total = 0;
    for (const t : string in texts) {
        total += int.parse(t) ?? 0;
    }
    print(total);
    return 0;
}
```

```text output
10
```

</details>

Next: [lambdas](/lambdas/).
