---
title: "Arrays"
description: "An array is an ordered list of values of one type."
---

An **array** is an ordered list of values of the same type. `int[]` is an array of `int`.

```saqut title="first.sqt"
int main() {
    let numbers : int[] = [10, 20, 30];
    print(numbers[0]);
    print(numbers.length);
    numbers[1] = 25;
    numbers.push(40);
    print(numbers.toString());
    return 0;
}
```

```text output
10
3
[10, 25, 30, 40]
```

## Line by line

- `[10, 20, 30]` creates the array.
- `numbers[0]` is the first **element**. The number in brackets is the **index** and starts at 0, so the last index is `length - 1`.
- `push` adds an element at the end.

A comma after the last element is allowed: `[1, 2, 3,]`. This is handy when you write one element on each line, because a new line needs no change to the line above.

```saqut title="comma.sqt"
int main() {
    let cities : string[] = [
        "Ankara",
        "Izmir",
    ];
    print(cities);
    return 0;
}
```

```text output
["Ankara", "Izmir"]
```

## Common operations

```saqut title="members.sqt"
int main() {
    let numbers : int[] = [5, 3, 8, 1];
    numbers.sort();
    print(numbers.toString());
    numbers.reverse();
    print(numbers.toString());
    print(numbers.contains(8).toString());
    print(numbers.indexOf(3) ?? -1);
    print(numbers.pop() ?? 0);
    numbers.insert(0, 99);
    print(numbers.removeAt(1));
    print(numbers.toString());
    print(numbers.slice(0, 2).toString());
    return 0;
}
```

```text output
[1, 3, 5, 8]
[8, 5, 3, 1]
true
2
1
8
[99, 5, 3]
[99, 5]
```

| Member | What it does |
|---|---|
| `length` | number of elements (no parentheses) |
| `push(x)`, `pop()` | add to and take from the end |
| `insert(i, x)`, `removeAt(i)` | add or remove at an index |
| `first()`, `last()`, `isEmpty()` | look without changing |
| `contains(x)`, `indexOf(x)` | search |
| `slice(a, b)`, `concat(other)` | a new array from parts |
| `sort()`, `reverse()`, `fill(x)`, `clear()` | change in place |

Members that may find nothing, such as `indexOf` and `pop`, give an [`opt`](/optional/) value; `??` says what to use instead. Members that take a function, such as `map` and `filter`, are in [lambdas](/lambdas/).

## Arrays inside arrays, and prepared arrays

`T.create(length)` makes an array of `length` zeros; `T.create(length, value)` fills it with `value`. It works for the basic types.

```saqut title="grid.sqt"
int main() {
    let grid : int[][] = [[1, 2], [3, 4]];
    print(grid[1][0]);
    let zeros : int[] = int.create(3);
    let sevens : int[] = int.create(3, 7);
    print(zeros.toString());
    print(sevens.toString());
    return 0;
}
```

```text output
3
[0, 0, 0]
[7, 7, 7]
```

## Arrays are shared

Assigning an array does not copy it. Both names refer to the same array:

```saqut title="shared.sqt"
int main() {
    let a : int[] = [1, 2, 3];
    let b : int[] = a;
    b[0] = 100;
    print(a[0]);
    return 0;
}
```

```text output
100
```

`a.slice(0, a.length)` makes a copy.

## Common mistakes

An index outside the array panics:

```saqut title="out.sqt"
int main() {
    let numbers : int[] = [10, 20, 30];
    print(numbers[3]);
    return 0;
}
```

```text panic
panic: array index out of bounds at out.sqt:3:11
```

All elements have one type:

```saqut title="mixed.sqt"
int main() {
    let values : int[] = [1, "two"];
    return 0;
}
```

```text error
mixed.sqt:2:30: error: array element: expected int, found string [TypeMismatch]
```

## Exercise

Compute the average of the grades 70, 90 and 80.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let grades : int[] = [70, 90, 80];
    let total = 0;
    for (const g : int in grades) {
        total += g;
    }
    print(total / grades.length);
    return 0;
}
```

```text output
80
```

</details>

Next: [string operations](/strings/).
