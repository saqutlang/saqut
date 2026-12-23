---
title: "break and continue"
description: "break leaves a loop; continue skips to the next round."
---

`break` leaves a loop. `continue` skips the rest of the current round and goes to the next one.

```saqut title="first.sqt"
int main() {
    for (let i : int = 1; i <= 10; i += 1) {
        if (i == 2) {
            continue;
        }
        if (i == 5) {
            break;
        }
        print(i);
    }
    return 0;
}
```

```text output
1
3
4
```

`2` is missing because of `continue`. Nothing from `5` on is printed because of `break`.

## A loop that ends in the middle

```saqut title="search.sqt"
int main() {
    let attempts : int = 0;
    let number : int = 1;
    while (true) {
        number *= 3;
        attempts += 1;
        if (number > 100) {
            break;
        }
    }
    print(attempts);
    print(number);
    return 0;
}
```

```text output
5
243
```

## Nested loops

Both act on the closest loop only:

```saqut title="nested.sqt"
int main() {
    for (let a : int = 1; a <= 2; a += 1) {
        for (let b : int = 1; b <= 5; b += 1) {
            if (b == 3) {
                break;
            }
            print(a.toString() + "," + b.toString());
        }
    }
    return 0;
}
```

```text output
1,1
1,2
2,1
2,2
```

## Common mistake

```saqut title="outside.sqt"
int main() {
    break;
    return 0;
}
```

```text error
outside.sqt:2:5: error: `break` is only allowed inside a loop [JumpOutsideLoop]
```

## Exercise

Add only the numbers that are not negative in `[3, -1, 4, -5, 6]`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let numbers : int[] = [3, -1, 4, -5, 6];
    let total : int = 0;
    for (const n : int in numbers) {
        if (n < 0) {
            continue;
        }
        total += n;
    }
    print(total);
    return 0;
}
```

```text output
13
```

</details>

Next: [yield](/yield/).
