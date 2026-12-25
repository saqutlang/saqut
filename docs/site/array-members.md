---
title: "Arrays"
description: "Every member of the array type."
---

All members of `T[]`. [Arrays](/arrays/) introduces them.

## Looking

| Member | Gives |
|---|---|
| `length` | number of elements |
| `isEmpty()` | whether there is none |
| `first()`, `last()` | `opt<T>`: `null` for an empty array |
| `contains(x)`, `indexOf(x)` | search; `indexOf` gives `opt<int>`. Needs an [`Equatable`](/generics/) element |
| `toString()`, `toString(n)` | text of the first 100 (or `n`) elements |

```saqut title="read.sqt"
int main() {
    let a : int[] = [4, 1, 3];
    print(a.length);
    print(a.isEmpty().toString());
    print(a.first() ?? -1);
    print(a.last() ?? -1);
    print(a.contains(3).toString());
    print(a.indexOf(3) ?? -1);
    print(a.toString());
    print(a.toString(2));
    return 0;
}
```

```text output
3
false
4
3
true
2
[4, 1, 3]
[4, 1, ... 1 more]
```

## Changing

| Member | Does | Fails |
|---|---|---|
| `push(x)` | adds at the end | |
| `pop()` | removes the last; `opt<T>` | |
| `insert(i, x)` | inserts before index `i`, `0 <= i <= length` | panic outside that |
| `removeAt(i)` | removes and returns element `i` | panic if out of range |
| `sort()`, `sortBy(key)` | ascending, keeping the order of equal ones | |
| `reverse()`, `fill(x)`, `clear()` | | |

```saqut title="change.sqt"
int main() {
    let a : int[] = [4, 1, 3];
    a.push(2);
    a.insert(0, 9);
    print(a.toString());
    print(a.removeAt(0));
    print(a.pop() ?? -1);
    a.sort();
    print(a.toString());
    a.reverse();
    print(a.toString());
    a.fill(0);
    print(a.toString());
    a.clear();
    print(a.length);
    return 0;
}
```

```text output
[9, 4, 1, 3, 2]
9
2
[1, 3, 4]
[4, 3, 1]
[0, 0, 0]
0
```

## Making new values

| Member | Gives | Fails |
|---|---|---|
| `slice(start, stop)` | elements from `start` up to `stop` | panic unless `0 <= start <= stop <= length` |
| `concat(other)` | this followed by `other` | |
| `map(f)`, `filter(f)` | a new array | |
| `find(f)`, `findIndex(f)` | `opt` | |
| `any(f)`, `all(f)`, `count(f)` | about the elements `f` accepts | |
| `reduce(start, f)` | one value built from all | |
| `forEach(f)` | runs `f` for each | |

```saqut title="make.sqt"
int main() {
    let a : int[] = [1, 2, 3, 4];
    print(a.slice(1, 3).toString());
    print(a.concat([5]).toString());
    print(a.map(int(n : int) { return n * 10; }).toString());
    print(a.filter(bool(n : int) { return n % 2 == 0; }).toString());
    print(a.find(bool(n : int) { return n > 1; }) ?? -1);
    print(a.findIndex(bool(n : int) { return n > 1; }) ?? -1);
    print(a.any(bool(n : int) { return n > 3; }).toString());
    print(a.all(bool(n : int) { return n > 3; }).toString());
    print(a.count(bool(n : int) { return n > 1; }));
    print(a.reduce(0, int(sum : int, n : int) { return sum + n; }));
    a.sortBy(int(n : int) { return -n; });
    a.forEach(void(n : int) { print(n); });
    return 0;
}
```

```text output
[2, 3]
[1, 2, 3, 4, 5]
[10, 20, 30, 40]
[2, 4]
2
1
true
false
3
10
4
3
2
1
```

A member can also be called directly on an array of constants:

```saqut
int main() {
    print(["a", "b", "c"].join("-"));
    print([1, 2, 3].map(int(n : int) { return n * n; }).toString());
    return 0;
}
```

```text output
a-b-c
[1, 4, 9]
```

Changing the number of elements of an array while a member or `for..in` is walking over it panics. `T.create(n)` and `T.create(n, value)` make an array for basic types; a negative `n` panics. `join` exists on `string[]`.

## More members

| Member | Gives | Fails |
|---|---|---|
| `sort(compare)` | sorts by your function: negative means the first goes first | |
| `swap(i, j)` | exchanges two elements | panic if out of range |
| `binarySearch(x)` | index in an array sorted ascending, `opt<int>`; meaningless if not sorted | |
| `lastIndexOf(x)`, `findLast(f)` | from the end; `opt` | |
| `equals(other)` | same length and equal elements | |
| `min()`, `max()`, `minBy(key)`, `maxBy(key)` | smallest or largest; `opt<T>` | |
| `sum()` | for number arrays | |
| `take(n)`, `skip(n)` | the first `n`, or all after them | panic if `n` is negative |
| `chunk(size)` | pieces of `size` elements | panic if `size` is below 1 |
| `partition(f)` | two arrays: those `f` accepts, then the rest | |
| `flatMap(f)` | the arrays `f` gives, joined | |
| `distinct()` | without repeats; slow for very large arrays | |
| `zip(other)` | pairs of the two arrays, as long as the shorter one | |

`Equatable` or `Comparable` elements are needed by the members that compare. `zip` gives `Pair<A, B>` values with `first` and `second`; `int[] range(start, stop)` gives the numbers from `start` up to, not including, `stop`. Import both names when you use them: `import { range, Pair } from "array";`.

- `struct Pair<A, B>`<br />`first : A`, `second : B`; what `zip` gives

```saqut title="arr.sqt"
import { range, Pair } from "array";

int main() {
    let a : int[] = [3, 1, 4, 1, 5];
    a.sort(int(x : int, y : int) { return y - x; });
    print(a.toString());
    a.swap(0, 4);
    print(a.toString());
    a.sort();
    print(a.binarySearch(4) ?? -1);
    print(a.lastIndexOf(1) ?? -1);
    print(a.findLast(bool(n : int) { return n < 4; }) ?? -1);
    print(a.equals([1, 1, 3, 4, 5]).toString());
    print(a.min() ?? 0);
    print(a.max() ?? 0);
    print(a.minBy(int(n : int) { return -n; }) ?? 0);
    print(a.maxBy(int(n : int) { return -n; }) ?? 0);
    print(a.sum());
    print(a.take(2).toString());
    print(a.skip(3).toString());
    print(a.chunk(2).length);
    let parts : int[][] = a.partition(bool(n : int) { return n > 2; });
    print(parts[0].toString() + " " + parts[1].toString());
    print(a.flatMap(int[](n : int) { return [n, n]; }).length);
    print(a.distinct().toString());
    let pairs : Pair<int, string>[] = a.zip(["a", "b"]);
    print(pairs[1].first);
    print(pairs[1].second);
    print(range(2, 6).toString());
    return 0;
}
```

```text output
[5, 4, 3, 1, 1]
[1, 4, 3, 1, 5]
3
1
3
true
1
5
5
1
14
[1, 1]
[4, 5]
3
[3, 4, 5] [1, 1]
10
[1, 3, 4, 5]
1
b
[2, 3, 4, 5]
```
