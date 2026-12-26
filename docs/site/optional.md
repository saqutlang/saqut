---
title: "opt and Empty Values"
description: "opt<T> is a value of type T that may also be empty."
---

Sometimes there is no answer: a search finds nothing, a person has no phone number. **`opt<T>`** means "a `T` or nothing". Nothing is written `null`. No other type can be `null`.

```saqut title="first.sqt"
opt<string> findName(id : int) {
    if (id == 1) {
        return "Ada";
    }
    return null;
}

int main() {
    print(findName(1) ?? "nobody");
    print(findName(2) ?? "nobody");
    return 0;
}
```

```text output
Ada
nobody
```

## Line by line

- `opt<string>` is the result type: a text, or nothing.
- `return null;` says there is none.
- `findName(2) ?? "nobody"` takes the value if there is one, otherwise what is after `??`.

The compiler does not let you use an `opt<T>` where a `T` is needed, so the empty case cannot be forgotten.

## Three ways to open it

`??` gives a fallback value. `== null` asks. `else { ... }` runs a block when empty; the block ends with `yield` (a replacement value) or leaves with `return`, `break` or `continue`.

```saqut title="else.sqt"
opt<int> half(n : int) {
    if (n % 2 == 0) {
        return n / 2;
    }
    return null;
}

int main() {
    let value : opt<int> = half(7);
    if (value == null) {
        print("no half");
    }

    let number : int = half(10) else {
        print("this does not run");
        return 1;
    };
    print(number);
    return 0;
}
```

```text output
no half
5
```

## Fields that may be empty

An `opt` field may be left out when the struct is made:

```saqut title="field.sqt"
struct Person {
    name : string;
    phone : opt<string>;
}

int main() {
    let p : Person = {name = "Ada"};
    print(p.phone ?? "no phone");
    p.phone = "555";
    print(p.phone ?? "no phone");
    return 0;
}
```

```text output
no phone
555
```

## Writing an opt

`toString()` of an `opt<T>` is the text of the value inside, or `null`. `print` writes it the same way:

```saqut title="optprint.sqt"
opt<int> half(n : int) {
    if (n % 2 == 0) {
        return n / 2;
    }
    return null;
}

int main() {
    print(half(10));
    print(half(7));
    print("result: " + half(8).toString());
    let halves : opt<int>[] = [half(2), half(3)];
    print(halves);
    return 0;
}
```

```text output
5
null
result: 4
[1, null]
```

## Common mistakes

Checking for `null` does not change the type; open the value with `??` or `else`:

```saqut title="direct.sqt"
int main() {
    let a : opt<int> = 5;
    let b : int = a;
    return 0;
}
```

```text error
direct.sqt:3:19: error: cannot initialize int variable `b` with opt<int> [TypeMismatch]
hint: it may be `null`: take the value out with `x else { ... }`, or give another one with `x ?? other`
```

A plain type cannot be `null`:

```saqut title="nullint.sqt"
int main() {
    let a : int = null;
    return 0;
}
```

```text error
nullint.sqt:2:19: error: `null` cannot be used as int: only an opt can be null [TypeMismatch]
hint: declare the type as `opt<int>`
```

## Exercise

Print the first element of an array, or -1 if it is empty. Then add an element and print again.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let numbers : int[] = [];
    print(numbers.first() ?? -1);
    numbers.push(8);
    print(numbers.first() ?? -1);
    return 0;
}
```

```text output
-1
8
```

</details>

Next: [errors](/errors/).
