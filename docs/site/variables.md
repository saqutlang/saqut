---
title: "Variables and Constants"
description: "A variable is a named place that holds a value; a constant is a name whose value is set once."
---

A **variable** is a name for a value, so that you can use the value later and change it.

```saqut title="first.sqt"
int main() {
    let score : int = 10;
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

`let score : int = 10;` has four parts:

| Part | Meaning |
|---|---|
| `let` | a new variable begins |
| `score` | its name |
| `: int` | its **type**, the kind of value it holds; `int` is a whole number |
| `= 10` | its first value |

`score = 25;` puts a new value in the same variable. `=` means "put the value on the right into the name on the left", not "is equal to".

## Constants

`const` declares a name that cannot be given another value. Use `const` by default and `let` when the value has to change.

```saqut title="shop.sqt"
int main() {
    const price : int = 40;
    let count : int = 3;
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
    let width : int = 4, height : int = 5;
    let area : int = width * height;
    print(area);
    return 0;
}
```

```text output
20
```

## Common mistakes

Changing a constant:

```saqut title="constw.sqt"
int main() {
    const limit : int = 10;
    limit = 11;
    return 0;
}
```

```text error
constw.sqt:3:5: error: cannot assign to `limit`: it is declared const [AssignToConst]
hint: declare it with `let` if it has to change
```

Leaving out the type:

```saqut title="notype.sqt"
int main() {
    let score = 10;
    return 0;
}
```

```text error
notype.sqt:2:9: error: `score` has no type (there is no type inference) [MissingTypeAnnotation]
hint: `score : type`
```

Using a name before it is declared:

```saqut title="noname.sqt"
int main() {
    print(score);
    let score : int = 10;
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
    let money : int = 100;
    const bread : int = 15;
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
