---
title: "yield"
description: "yield is a shorter way to fill a variable from an if, a switch or a loop."
---

You can write any saQut program without `yield`. It only makes two common pieces of code shorter: choosing a value and building a list. If this page is hard today, skip it and come back later.

## Choosing a value

This is the way you already know. Make a variable, then fill it inside the `if`:

```saqut title="long.sqt"
int main() {
    let n = 7;
    let kind : string = "";
    if (n % 2 == 0) {
        kind = "even";
    } else {
        kind = "odd";
    }
    print(kind);
    return 0;
}
```

```text output
odd
```

The variable first holds an empty text that nobody wants. With `yield` the `if` itself gives the value:

```saqut title="short.sqt"
int main() {
    let n = 7;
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

Read `yield "odd";` as "the value is `"odd"`". Three things changed:

- `let kind : string =` stands in front of the `if`.
- `yield` stands where `kind = ` stood.
- There is a `;` after the last `}`, because the whole thing is one `let` statement.

`switch` works the same way:

```saqut title="switch.sqt"
int main() {
    let day = 6;
    let name : string = switch (day) {
        case 6: yield "Saturday";
        case 7: yield "Sunday";
        default: yield "weekday";
    };
    print(name);
    return 0;
}
```

```text output
Saturday
```

## Building a list

The way you already know: start with an empty [array](/arrays/) and `push` in the loop.

```saqut title="longlist.sqt"
int main() {
    let squares : int[] = [];
    for (let i = 1; i <= 5; i += 1) {
        squares.push(i * i);
    }
    print(squares.toString());
    return 0;
}
```

```text output
[1, 4, 9, 16, 25]
```

With `yield` the loop itself gives the list:

```saqut title="shortlist.sqt"
int main() {
    let squares : int[] = for (let i = 1; i <= 5; i += 1) {
        yield i * i;
    };
    print(squares.toString());
    return 0;
}
```

```text output
[1, 4, 9, 16, 25]
```

## One word, two jobs

| Where | What `yield x;` does | What you get |
|---|---|---|
| `if`, `switch`, [`catch`](/errors/) | gives the value and **ends** the block | one value |
| `for`, `while` | adds one element and the loop **goes on** | an array |

And `return`? It ends the whole function. `yield` never leaves the function.

## Leaving elements out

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
    let age = 12;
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
hint: it may be `null`: take the value out with `x else { ... }`, or give another one with `x ?? other`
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
