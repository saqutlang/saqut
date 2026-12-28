---
title: "Variables and Constants"
description: "A variable is a named place that holds a value; a constant is a name whose value is set once."
---

A **variable** is a name for a value, so that you can use the value later and change it.

```saqut title="first.sqt"
int main() {
    let score = 10;
    print(score);
    score = 25;
    print(score);
    return 0;
}
```

```text output
10
25
```

## Line by line

`let score = 10;` has three parts:

| Part | Meaning |
|---|---|
| `let` | a new variable begins |
| `score` | its name |
| `= 10` | its first value |

Every variable also has a **type**, the kind of value it holds. `10` is a whole number, so the type of `score` is `int`. It stays `int` for good.

`score = 25;` puts a new value in the same variable. `=` means "put the value on the right into the name on the left", not "is equal to".

## Names

A name is made of the English letters `a` to `z` and `A` to `Z`, digits and `_`. It cannot start with a digit. Upper and lower case are different: `score` and `Score` are two names.

Some words belong to the language and cannot be names. Besides words you write in programs, such as `int`, `if` or `return` (and, from 2.0.1, [`static`](/classes/#static-members-of-the-class-itself) and [`defer`](/errors/#cleaning-up-defer)), these are also reserved: `interface`, `virtual`, `override`, `extends`, `implements`, `protected`, `super`, `weak`, `in`, `unsafe`, `is`, `match`, `union`, `abstract`, `constructor`, `async`, `await`, `try`, `throw`, `finally`, `operator`, `typeof`, `instanceof`, `macro`.

```saqut title="reserved.sqt"
int main() {
    let match = 1;
    return 0;
}
```

```text error
reserved.sqt:2:9: error: `match` is a reserved word and cannot be a name [UnsupportedSyntax]
hint: the word is reserved: choose another name
```

The words from `is` to `macro` in that list, and `defer`, are still allowed as the name of a struct or class field, a method or an enum value.

## Constants

`const` declares a name that cannot be given another value. Use `const` by default and `let` when the value has to change.

```saqut title="shop.sqt"
int main() {
    const price = 40;
    let count = 3;
    let total : int = price * count;
    print(total);

    total += 5;
    print(total);
    return 0;
}
```

```text output
120
125
```

`total += 5;` is short for `total = total + 5;`. The forms `-=`, `*=`, `/=` and `%=` work the same way. saQut has no `++` or `--`; write `i += 1`.

Several names can be declared in one statement:

```saqut title="blockscope.sqt"
int main() {
    let width = 4, height = 5;
    let area : int = width * height;
    print(area);
    return 0;
}
```

```text output
20
```

## When to write the type

You write the type after the name, as in `let score : int = 10;`. You may leave it out only when the first value shows it on the same line:

| First value | Type |
|---|---|
| `true`, `false` | `bool` |
| a whole number: `10`, `-3`, `0xff` | `int` |
| a number with a point: `2.5` | `double` |
| text: `"Ada"` | `string` |
| `new Counter()` | `Counter`, see [classes](/classes/) |

In every other case the type is required: the result of a function call or of a calculation, another variable, an array, a [struct](/structs/) and `null`. It is also required for the parameters of a function, its result, the fields of a struct or class and the loop variable of [`for..in`](/for-in/).

```saqut title="typed.sqt"
int twice(n : int) {
    return n * 2;
}

int main() {
    let name : string = "Ada";
    let score : int = twice(5);
    let prices : int[] = [3, 4];
    print(name);
    print(score);
    print(prices.length);
    return 0;
}
```

```text output
Ada
10
2
```

Writing the type is never wrong. Write it when it helps the reader, or when you want another type, such as `let big : long = 10;`.

## Common mistakes

Changing a constant:

```saqut title="constw.sqt"
int main() {
    const limit = 10;
    limit = 11;
    return 0;
}
```

```text error
constw.sqt:3:5: error: cannot assign to `limit`: it is declared const [AssignToConst]
hint: declare it with `let` if it has to change
```

Leaving out the type where the line does not show it:

```saqut title="notype.sqt"
int twice(n : int) {
    return n * 2;
}

int main() {
    let score = twice(5);
    return 0;
}
```

```text error
notype.sqt:6:9: error: `score` has no type: only a literal or `new T(...)` lets you leave it out [MissingTypeAnnotation]
hint: write `score : int`
```

A whole number too large for `int`. Write the type, here `long`:

```saqut title="big.sqt"
int main() {
    let people = 3000000000;
    return 0;
}
```

```text error
big.sqt:2:18: error: the literal 3000000000 does not fit int [LiteralOutOfRange]
hint: write the type: `let people : long = ...`
```

Using a name before it is declared:

```saqut title="noname.sqt"
int main() {
    print(score);
    let score = 10;
    return 0;
}
```

```text error
noname.sqt:2:11: error: unknown name `score` [UndefinedName]
```

## Exercise

You have 100 coins and buy two loaves of bread that cost 15 each. Print what is left. Use a constant for the price.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let money = 100;
    const bread = 15;
    money -= bread;
    money -= bread;
    print(money);
    return 0;
}
```

```text output
70
```

</details>

Next: [data types](/data-types/).
