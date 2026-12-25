---
title: "map and set"
description: "Find a value by its key with Map, keep each value once with Set."
---

A **map** stores values under keys. You give the key `"apple"` and get back the number stored for it. A **set** stores values without repeats. The two come from the `map` and `set` modules.

Counting words is the usual first program for a map:

```saqut title="count.sqt"
import { Map } from "map";

int main() {
    let text : string = "red blue red green red blue";
    let counts : Map<string, int> = new Map<string, int>();
    for (const word : string in text.words()) {
        counts.set(word, counts.getOr(word, 0) + 1);
    }
    for (const name : string, count : int in counts) {
        print(name + ": " + count.toString());
    }
    return 0;
}
```

```text output
red: 3
blue: 2
green: 1
```

## Line by line

- `import { Map } from "map";` brings the type in.
- `Map<string, int>` has `string` keys and `int` values. `new Map<string, int>()` makes an empty one.
- `getOr(word, 0)` is the number stored for `word`, or `0` when the word is not there yet.
- `set(word, ...)` stores the new number.
- `for (const name : string, count : int in counts)` visits every key with its value, in the order the keys were first added. Both types are written.

## Map members

- `void set(key : K, value : V)`<br />stores a value; a key that is already there keeps its place in the order
- `opt<V> get(key : K)`<br />the value, or `null` when the key is not there (see [opt](/optional/))
- `V getOr(key : K, fallback : V)`<br />the value, or `fallback`
- `bool has(key : K)`<br />is the key there
- `bool remove(key : K)`<br />removes the key; `false` when it was not there
- `int length()`<br />the number of keys
- `void clear()`<br />removes everything
- `K[] keys()`, `V[] values()`<br />a new [array](/arrays/) of the keys or of the values
- `Entry<K, V>[] entries()`<br />a new array of pairs; an `Entry` is a [struct](/structs/) with the fields `key` and `value`
- `void forEach(action : void(K, V))`<br />calls a function with every key and value
- `MapIterator<K, V> iterator()`<br />what `for..in` uses; you do not need to call it
- `Map<K, V> mapOf(entries : Entry<K, V>[])`<br />a function that builds a map from pairs; a repeated key keeps its first place and its last value

The `iterator()` walker has `next()`, `key()`, `value()` and `stale()` (true after a key was added or removed). The module exports it as `MapIterator`. How to give your own class such a walker is on the [classes](/classes/) page.

```saqut title="lookup.sqt"
import { Map } from "map";

int main() {
    let ages : Map<string, int> = new Map<string, int>();
    ages.set("Ada", 36);
    ages.set("Alan", 41);
    ages.set("Ada", 37);

    print(ages.length());
    print(ages.has("Ada"));
    print(ages.get("Ada"));
    print(ages.get("Grace"));
    print(ages.getOr("Grace", 0));
    print(ages.remove("Alan"));
    print(ages.remove("Alan"));
    print(ages.length());
    ages.clear();
    print(ages.length());
    return 0;
}
```

```text output
2
true
37
null
0
true
false
1
0
```

## Arrays from a map

`keys()`, `values()` and `entries()` make new arrays. Changing the map afterwards does not change them. That makes them the way to remove keys while you look at all of them:

```saqut title="arrays.sqt"
import { Map, Entry } from "map";

int main() {
    let stock : Map<string, int> = new Map<string, int>();
    stock.set("apple", 5);
    stock.set("pear", 0);
    stock.set("fig", 12);

    print(stock.keys());
    print(stock.values());
    for (const item : Entry<string, int> in stock.entries()) {
        print(item.key + " = " + item.value.toString());
    }

    for (const name : string in stock.keys()) {
        if (stock.getOr(name, 0) == 0) {
            stock.remove(name);
        }
    }
    print(stock.keys());

    stock.forEach(void(name : string, count : int) {
        stock.set(name, count * 2);
    });
    print(stock.values());
    return 0;
}
```

```text output
["apple", "pear", "fig"]
[5, 0, 12]
apple = 5
pear = 0
fig = 12
["apple", "fig"]
[10, 24]
```

Inside `forEach` you may change the value of a key, as the last loop does. You may not add or remove a key.

To sort by value, sort the array of entries. A map itself keeps the order of insertion:

```saqut title="sorted.sqt"
import { Map, Entry } from "map";

int main() {
    let counts : Map<string, int> = new Map<string, int>();
    for (const word : string in "b a c a c a".words()) {
        counts.set(word, counts.getOr(word, 0) + 1);
    }
    let entries : Entry<string, int>[] = counts.entries();
    entries.sortBy(int(entry : Entry<string, int>) { return -entry.value; });
    for (const entry : Entry<string, int> in entries) {
        print(entry.value.toString() + "  " + entry.key);
    }
    return 0;
}
```

```text output
3  a
2  c
1  b
```

## Sets

A `Set<T>` holds each value once. It keeps the order in which the values were added.

- `bool add(value : T)`<br />adds; `false` when it was already there
- `bool has(value : T)`, `bool remove(value : T)`, `int length()`, `void clear()`
- `T[] items()`<br />a new array of the values
- `Set<T> union(other : Set<T>)`<br />values of either set
- `Set<T> intersect(other : Set<T>)`<br />values in both
- `Set<T> subtract(other : Set<T>)`<br />values of this set that are not in the other
- `SetIterator<T> iterator()`<br />what `for..in` uses; its type is `SetIterator`, with `next()`, `value()` and `stale()`
- `Set<T> setOf(items : T[])`<br />a function that builds a set from an array

The three set operations make a new set and leave both inputs as they are.

```saqut title="set.sqt"
import { Set, setOf } from "set";

int main() {
    let seen : Set<int> = new Set<int>();
    print(seen.add(3));
    print(seen.add(1));
    print(seen.add(3));
    print(seen.has(1));
    print(seen.length());
    print(seen.items());
    print(seen.remove(1));
    for (const n : int in seen) {
        print(n);
    }
    seen.clear();
    print(seen.length());

    let a : Set<string> = setOf(["ali", "bora", "cem"]);
    let b : Set<string> = setOf(["bora", "deniz"]);
    print(a.union(b).items());
    print(a.intersect(b).items());
    print(a.subtract(b).items());
    return 0;
}
```

```text output
true
true
false
true
2
[3, 1]
true
3
0
["ali", "bora", "cem", "deniz"]
["bora"]
["ali", "cem"]
```

## Which types can be keys

A key, and a value of a set, is an integer, a `byte`, a `bool`, a `string` or an [enum](/enums/) value. These types are called *hashable*: a map can compute a number from them to find them quickly. A struct cannot be a key.

```saqut title="enumkey.sqt"
import { Map } from "map";

enum Color { Red, Green }

int main() {
    let paint : Map<Color, int> = new Map<Color, int>();
    paint.set(Color.Green, 2);
    paint.set(Color.Red, 7);
    for (const color : Color, liters : int in paint) {
        print(color.toString() + " " + liters.toString());
    }
    return 0;
}
```

```text output
Green 2
Red 7
```

```saqut title="structkey.sqt"
import { Map } from "map";

struct Point {
    x : int;
    y : int;
}

int main() {
    let names : Map<Point, string> = new Map<Point, string>();
    return 0;
}
```

```text error
structkey.sqt:9:21: error: Point is not Hashable (needed by `K` of `Map`): only integers, `byte`, `bool`, `string` and enum values can be keys [TypeMismatch]
structkey.sqt:9:46: error: Point is not Hashable (needed by `K` of `Map`): only integers, `byte`, `bool`, `string` and enum values can be keys [TypeMismatch]
```

To use two numbers as a key, join them into a text, for example `"3,4"`.

## Sending to a thread

A `Map` or a `Set` cannot be given to another [thread](/threads/). Send its contents instead, as arrays, and build a new one on the other side with `mapOf` or `setOf`:

```saqut title="send.sqt"
import { Map, Entry, mapOf } from "map";
import { Set, setOf } from "set";

void report(entries : channel<Entry<string, int>[]>, tags : channel<string[]>,
            done : channel<int>) {
    let stock : Map<string, int> = mapOf(entries.receive() ?? []);
    let wanted : Set<string> = setOf(tags.receive() ?? []);
    for (const name : string, count : int in stock) {
        if (wanted.has(name)) {
            print(name + ": " + count.toString());
        }
    }
    done.send(0);
}

int main() {
    let stock : Map<string, int> = new Map<string, int>();
    stock.set("apple", 5);
    stock.set("fig", 12);
    let wanted : Set<string> = setOf(["fig"]);

    let entries : channel<Entry<string, int>[]> = channel<Entry<string, int>[]>(1);
    let tags : channel<string[]> = channel<string[]>(1);
    let done : channel<int> = channel<int>(1);
    spawn report(entries, tags, done);
    entries.send(stock.entries());
    tags.send(wanted.items());
    done.receive();
    return 0;
}
```

```text output
fig: 12
```

Passing the map itself is refused:

```saqut title="sendmap.sqt"
import { Map } from "map";

void count(stock : Map<string, int>) {
    print(stock.length());
}

int main() {
    let stock : Map<string, int> = new Map<string, int>();
    spawn count(stock);
    return 0;
}
```

```text error
sendmap.sqt:9:17: error: class `Map<string, int>` cannot be a spawn argument [NotSendable]
  hint: send its contents: `entries()`
```

## Common mistake

Adding or removing a key while a `for..in` walks the map stops the program. The same holds for `forEach` and for sets:

```saqut title="changed.sqt"
import { Map } from "map";

int main() {
    let stock : Map<string, int> = new Map<string, int>();
    stock.set("apple", 5);
    for (const name : string, count : int in stock) {
        stock.set(name + " juice", count);
    }
    return 0;
}
```

```text panic
panic: map or set changed during for-each at changed.sqt:6:5
```

The fix is to walk an array from `keys()` (or `items()` for a set), as shown above.

## Exercise

Given `[3, 1, 3, 2, 1]`, print the numbers without repeats, in the order they first appear.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { setOf } from "set";

int main() {
    let numbers : int[] = [3, 1, 3, 2, 1];
    print(setOf(numbers).items());
    return 0;
}
```

```text output
[3, 1, 2]
```

</details>

Next: [for..in](/for-in/).
