---
title: "Arrays"
description: "Every member of the array type."
tableOfContents:
  maxHeadingLevel: 4
---

All members of `T[]`. [Arrays](/arrays/) introduces them.

## Reference

Members of an array need no import. Only [`Pair`](/array-members/#pair) and [`range`](/array-members/#range) do: `import { range, Pair } from "array";`. `T` is the element type.

Two more are part of the language:

- `length : int`: the number of elements.
- `push(value)`: adds at the end.

Changing the number of elements while a member or `for..in` is walking over the array panics. `T.create(length)` and `T.create(length, value)` make an array for basic types; a negative `length` panics.

Members that compare elements need them to be [`Equatable` or `Comparable`](/generics/).

### isEmpty

```saqut signature
bool isEmpty<T>()
```

Says whether the array has no element.

### first

```saqut signature
opt<T> first<T>()
```

Gives the first element, `null` for an empty array.

### last

```saqut signature
opt<T> last<T>()
```

Gives the last element, `null` for an empty array.

### pop

```saqut signature
opt<T> pop<T>()
```

Removes and gives the last element, `null` for an empty array.

### insert

```saqut signature
void insert<T>(index : int, value : T)
```

Puts `value` before position `index`; `index == length` adds at the end.

**Parameters**

- **index** (`int`): position, 0 to `length`
- **value** (`T`): element to add

**Errors**: Panics if `index` is outside that.

### removeAt

```saqut signature
T removeAt<T>(index : int)
```

Removes and gives the element at `index`.

**Parameters**

- **index** (`int`): position of the element

**Errors**: Panics if `index` is out of range.

### indexOf

```saqut signature
opt<int> indexOf<T : Equatable>(wanted : T)
```

Gives the position of the first `wanted`, or `null`.

**Parameters**

- **wanted** (`T`): element to look for

### contains

```saqut signature
bool contains<T : Equatable>(wanted : T)
```

Says whether `wanted` is in the array.

**Parameters**

- **wanted** (`T`): element to look for

### find

```saqut signature
opt<T> find<T>(matches : bool(T))
```

Gives the first element `matches` accepts, or `null`.

**Parameters**

- **matches** (`bool(T)`): your test; `true` accepts

### findIndex

```saqut signature
opt<int> findIndex<T>(matches : bool(T))
```

Like [`find`](/array-members/#find), but gives the position.

**Parameters**

- **matches** (`bool(T)`): your test

### filter

```saqut signature
T[] filter<T>(keep : bool(T))
```

Gives a new array with the elements `keep` accepts.

**Parameters**

- **keep** (`bool(T)`): your test

### map

```saqut signature
U[] map<T, U>(transform : U(T))
```

Gives a new array with `transform` applied to every element.

**Parameters**

- **transform** (`U(T)`): your function

### forEach

```saqut signature
void forEach<T>(action : void(T))
```

Calls `action` for every element, in order.

**Parameters**

- **action** (`void(T)`): your function

### reduce

```saqut signature
A reduce<T, A>(initial : A, step : A(A, T))
```

Builds one value: it starts with `initial` and calls `step` with the value so far and each element.

**Parameters**

- **initial** (`A`): the starting value, given back for an empty array
- **step** (`A(A, T)`): your function

### sort

```saqut signature
void sort<T : Comparable>()
void sort<T>(compare : int(T, T))
```

Sorts the array itself; equal elements keep their order. Without `compare` it goes from small to large.

**Parameters**

- **compare** (`int(T, T)`): your order: negative means the first argument goes first, 0 means equal, positive means the second goes first

**Errors**: With `compare`: panics if it changes the length of the array.

### sortBy

```saqut signature
void sortBy<T, K : Comparable>(key : K(T))
```

Sorts the array itself by the value `key` gives for each element, small to large.

**Parameters**

- **key** (`K(T)`): gives the value to sort by

### slice

```saqut signature
T[] slice<T>(start : int, stop : int)
```

Gives the elements from `start` up to, not including, `stop` as a new array.

**Parameters**

- **start** (`int`): first element taken
- **stop** (`int`): first element not taken

**Errors**: Panics unless `0 <= start <= stop <= length`.

### join

```saqut signature
string join(separator : string)
```

Joins a `string[]` into one string with `separator` between the items.

**Parameters**

- **separator** (`string`): text between items

### toString

```saqut signature
string toString<T>()
string toString<T>(count : int)
```

Gives text like `[1, 2, 3]`. It shows at most 100 elements, or `count`, then `... N more`.

**Parameters**

- **count** (`int`): elements to show

### clear

```saqut signature
void clear<T>()
```

Removes every element.

### fill

```saqut signature
void fill<T>(value : T)
```

Sets every element to `value`.

**Parameters**

- **value** (`T`): the new value

### any

```saqut signature
bool any<T>(matches : bool(T))
```

Says whether `matches` accepts at least one element; `false` for an empty array.

**Parameters**

- **matches** (`bool(T)`): your test

### all

```saqut signature
bool all<T>(matches : bool(T))
```

Says whether `matches` accepts every element; `true` for an empty array.

**Parameters**

- **matches** (`bool(T)`): your test

### count

```saqut signature
int count<T>(matches : bool(T))
```

Counts the elements `matches` accepts.

**Parameters**

- **matches** (`bool(T)`): your test

### concat

```saqut signature
T[] concat<T>(other : T[])
```

Gives this array followed by `other`, as a new array.

**Parameters**

- **other** (`T[]`): the array added at the end

### reverse

```saqut signature
void reverse<T>()
```

Reverses the array itself.

### swap

```saqut signature
void swap<T>(first : int, second : int)
```

Exchanges two elements.

**Parameters**

- **first** (`int`): position of one
- **second** (`int`): position of the other

**Errors**: Panics if a position is out of range.

### binarySearch

```saqut signature
opt<int> binarySearch<T : Comparable>(
    wanted : T
)
```

Fast search in an array sorted from small to large. Gives the first position of `wanted`, or `null`. In an unsorted array the answer means nothing.

**Parameters**

- **wanted** (`T`): element to look for

### lastIndexOf

```saqut signature
opt<int> lastIndexOf<T : Equatable>(
    wanted : T
)
```

Gives the position of the last `wanted`, or `null`.

**Parameters**

- **wanted** (`T`): element to look for

### findLast

```saqut signature
opt<T> findLast<T>(matches : bool(T))
```

Gives the last element `matches` accepts, or `null`.

**Parameters**

- **matches** (`bool(T)`): your test

### equals

```saqut signature
bool equals<T : Equatable>(other : T[])
```

Says whether both arrays have the same length and equal elements in the same order.

**Parameters**

- **other** (`T[]`): the array to compare with

### min

```saqut signature
opt<T> min<T : Comparable>()
```

Gives the smallest element, `null` for an empty array.

### max

```saqut signature
opt<T> max<T : Comparable>()
```

Gives the largest element, `null` for an empty array.

### minBy

```saqut signature
opt<T> minBy<T, K : Comparable>(key : K(T))
```

Gives the element with the smallest `key`, or `null`.

**Parameters**

- **key** (`K(T)`): gives the value to compare

### maxBy

```saqut signature
opt<T> maxBy<T, K : Comparable>(key : K(T))
```

Gives the element with the largest `key`, or `null`.

**Parameters**

- **key** (`K(T)`): gives the value to compare

### sum

```saqut signature
int sum()
uint sum()
long sum()
ulong sum()
double sum()
decimal sum()
```

Adds the numbers of a number array; 0 for an empty one. An overflow behaves like `+`.

### take

```saqut signature
T[] take<T>(count : int)
```

Gives the first `count` elements, all of them if there are fewer.

**Parameters**

- **count** (`int`): how many

**Errors**: Panics if `count` is negative.

### skip

```saqut signature
T[] skip<T>(count : int)
```

Gives the elements after the first `count`; none if there are fewer.

**Parameters**

- **count** (`int`): how many to leave out

**Errors**: Panics if `count` is negative.

### chunk

```saqut signature
T[][] chunk<T>(size : int)
```

Cuts the array into pieces of `size` elements; the last one may be shorter.

**Parameters**

- **size** (`int`): elements in one piece

**Errors**: Panics if `size` is below 1.

### partition

```saqut signature
T[][] partition<T>(matches : bool(T))
```

Gives two arrays: the elements `matches` accepts, then the others.

**Parameters**

- **matches** (`bool(T)`): your test

### flatMap

```saqut signature
U[] flatMap<T, U>(transform : U[](T))
```

Calls `transform` for every element and joins the arrays it gives.

**Parameters**

- **transform** (`U[](T)`): gives an array for one element

### distinct

```saqut signature
T[] distinct<T : Equatable>()
```

Gives the elements without repeats, in the order they first appear. It is slow for very large arrays.

### Pair

```saqut signature
struct Pair<A, B> {
    first : A;
    second : B;
}
```

Two values together; [`zip`](/array-members/#zip) gives them.

**Fields**

- **first** (`A`): the value from this array
- **second** (`B`): the value from the other

### zip

```saqut signature
Pair<T, U>[] zip<T, U>(other : U[])
```

Pairs the elements of two arrays side by side, as many as the shorter one has.

**Parameters**

- **other** (`U[]`): the second array

### range

```saqut signature
int[] range(start : int, stop : int)
```

Gives the numbers from `start` up to, not including, `stop`; none if `stop` is not above `start`.

**Parameters**

- **start** (`int`): first number
- **stop** (`int`): end, not included

## Examples

### Looking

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

### Changing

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

### Making new values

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
