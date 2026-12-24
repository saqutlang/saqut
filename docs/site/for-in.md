---
title: "for..in"
description: "for..in visits every element of an array or every letter of a text, in order."
---

`for..in` runs a block once for every element of a list. A list such as `["apple", "pear"]` is an [array](/arrays/).

```saqut title="first.sqt"
int main() {
    let fruits : string[] = ["apple", "pear", "fig"];
    for (const fruit : string in fruits) {
        print(fruit);
    }
    return 0;
}
```

```text output
apple
pear
fig
```

## Line by line

`for (const fruit : string in fruits)` reads: for each `fruit`, a `string`, in `fruits`. The type has to be the element type of the array, and it is always written here. Use `let` instead of `const` if you want to change the local name; the array stays as it is.

## Examples

```saqut title="total.sqt"
int main() {
    let prices : int[] = [12, 30, 7];
    let total = 0;
    for (const price : int in prices) {
        total += price;
    }
    print(total);
    return 0;
}
```

```text output
49
```

Over a text, `for..in` gives the letters one by one:

```saqut title="letters.sqt"
int main() {
    for (const letter : string in "kuş") {
        print(letter);
    }
    return 0;
}
```

```text output
k
u
ş
```

With `uint` as the type it gives the number of each letter (its **code point**):

```saqut title="codepoints.sqt"
int main() {
    for (const code : uint in "ab") {
        print(code.toString());
    }
    return 0;
}
```

```text output
97
98
```

## Common mistakes

The wrong element type:

```saqut title="wrongtype.sqt"
int main() {
    let prices : int[] = [1, 2];
    for (const price : string in prices) {
        print(price);
    }
    return 0;
}
```

```text error
wrongtype.sqt:3:5: error: the loop variable has type string but the elements are int [TypeMismatch]
hint: write `const price : int`
```

Changing the number of elements while walking over them panics:

```saqut title="grow.sqt"
int main() {
    let numbers : int[] = [1, 2, 3];
    for (const n : int in numbers) {
        numbers.push(n);
    }
    return 0;
}
```

```text panic
panic: array length changed during for-each at grow.sqt:3:5
```

`for..in` has no index. If you need the position, use a [`for` loop](/for-loop/).

## Exercise

Find the largest number in `[4, 19, 8, 15]`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let numbers : int[] = [4, 19, 8, 15];
    let largest : int = numbers[0];
    for (const n : int in numbers) {
        if (n > largest) {
            largest = n;
        }
    }
    print(largest);
    return 0;
}
```

```text output
19
```

</details>

Next: [break and continue](/break-continue/).
