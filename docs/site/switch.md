---
title: "switch"
description: "switch picks one branch by comparing a value with several possibilities."
---

`switch` compares one value with several possibilities and runs the matching branch.

```saqut title="first.sqt"
int main() {
    let day : int = 3;
    switch (day) {
        case 1:
            print("Monday");
        case 2:
            print("Tuesday");
        case 3:
            print("Wednesday");
        default:
            print("another day");
    }
    return 0;
}
```

```text output
Wednesday
```

## Line by line

- `switch (day)` is the value being examined.
- `case 3:` runs when `day` equals 3. Only that branch runs; there is no `break` to write and execution does not fall into the next case.
- `default:` runs when nothing else matched.

## Several values in one case

Separate them with commas. `switch` works with whole numbers, text and [enums](/enums/).

```saqut title="several.sqt"
int main() {
    let month : string = "July";
    switch (month) {
        case "December", "January", "February":
            print("winter");
        case "June", "July", "August":
            print("summer");
        default:
            print("spring or autumn");
    }
    return 0;
}
```

```text output
summer
```

## switch that gives a value

```saqut title="value.sqt"
int main() {
    let size : string = "M";
    let price : int = switch (size) {
        case "S": yield 80;
        case "M": yield 90;
        default: yield 100;
    };
    print(price);
    return 0;
}
```

```text output
90
```

Without `default` the result may be empty (see [opt](/optional/)), except over an enum where every value is listed.

## Common mistakes

The same value twice:

```saqut title="dup.sqt"
int main() {
    let day : int = 1;
    switch (day) {
        case 1:
            print("a");
        case 1:
            print("b");
    }
    return 0;
}
```

```text error
dup.sqt:6:14: error: this case value is handled twice [DuplicateDeclaration]
```

A case of another type:

```saqut title="wrongtype.sqt"
int main() {
    let day : int = 1;
    switch (day) {
        case "1":
            print("a");
    }
    return 0;
}
```

```text error
wrongtype.sqt:4:14: error: a case value must be int, found string [TypeMismatch]
```

## Exercise

Given an operator as text (`+`, `-` or `*`), compute it on 6 and 7.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let op : string = "*";
    let result : int = switch (op) {
        case "+": yield 6 + 7;
        case "-": yield 6 - 7;
        case "*": yield 6 * 7;
        default: yield 0;
    };
    print(result);
    return 0;
}
```

```text output
42
```

</details>

Next: [while loop](/while-loop/).
