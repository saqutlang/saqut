---
title: "yield"
description: "yield hands a value out of an if, switch or loop that is used as a value."
---

`if`, `switch`, `while` and `for` can be used where a value is expected. `yield` hands a value out of them.

```saqut title="first.sqt"
int main() {
    let n : int = 7;
    let kind : string = if (n % 2 == 0) {
        yield "even";
    } else {
        yield "odd";
    };
    print(kind);
    return 0;
}
```

```text output
odd
```

`yield` does not leave the function; `return` does.

## A loop that builds a list

In a loop, every `yield` adds one element. The result is an [array](/arrays/).

```saqut title="loop.sqt"
int main() {
    let squares : int[] = for (let i : int = 1; i <= 5; i += 1) {
        yield i * i;
    };
    print(squares.toString());
    return 0;
}
```

```text output
[1, 4, 9, 16, 25]
```

A round without `yield` adds nothing, so a loop can filter:

```saqut title="filter.sqt"
int main() {
    let words : string[] = ["sun", "", "moon", ""];
    let filled : string[] = for (const w : string in words) {
        if (w != "") {
            yield w;
        }
    };
    print(filled.toString());
    return 0;
}
```

```text output
["sun", "moon"]
```

`break` stops the collecting. A loop that never yields gives an empty array.

## Without else

An `if` without `else` may have no value, so its type is [`opt<T>`](/optional/), "a value or nothing". `??` supplies the value to use when there is nothing.

```saqut title="noelse.sqt"
int main() {
    let age : int = 12;
    let ticket : opt<int> = if (age >= 18) {
        yield 100;
    };
    print(ticket ?? 0);
    return 0;
}
```

```text output
0
```

## Common mistakes

Expecting a plain value from an `if` without `else`:

```saqut title="missing.sqt"
int main() {
    let n : int = 1;
    let label : string = if (n > 0) {
        yield "positive";
    };
    return 0;
}
```

```text error
missing.sqt:3:26: error: cannot initialize string variable `label` with opt<string> [TypeMismatch]
hint: convert explicitly with `as`
```

Branches with different types:

```saqut title="mixed.sqt"
int main() {
    let n : int = 1;
    let label : string = if (n > 0) {
        yield "positive";
    } else {
        yield 0;
    };
    return 0;
}
```

```text error
mixed.sqt:6:9: error: the branches give different types: string and int [TypeMismatch]
```

## Exercise

From `[1, 2, 3, 4, 5, 6]` make a list of the even numbers doubled.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let numbers : int[] = [1, 2, 3, 4, 5, 6];
    let doubledEven : int[] = for (const n : int in numbers) {
        if (n % 2 == 0) {
            yield n * 2;
        }
    };
    print(doubledEven.toString());
    return 0;
}
```

```text output
[4, 8, 12]
```

</details>

Next: [functions](/functions/).
