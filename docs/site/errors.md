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

`saqut check` and the editor warn about it:

```sh
saqut check warn.sqt
```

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
