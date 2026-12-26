---
title: "serialize"
description: "Turn values into bytes and back, for caches and temporary storage."
tableOfContents:
  maxHeadingLevel: 4
---

To **serialize** a value is to turn it into bytes, so that it can be kept in a file. To **deserialize** is to read the value back from those bytes.

## Reference

Both names need an import from `"serialize"`. The type must be `Serializable`: see [What can be serialized](/serialize/#what-can-be-serialized).

**Error types**: an entry names the `type` of its [error](/errors/).

### serialize

```saqut signature
byte[] serialize<T : Serializable>(
    value : T
)
```

The value as compact bytes. A struct or array reached twice is written once; cycles are kept.

**Parameters**

- **value** (`T`): the value

### deserialize

```saqut signature
Result<T> deserialize<T : Serializable>(
    data : byte[]
)
```

Reads the value back. You write the type: `deserialize<City>(data)`.

**Parameters**

- **data** (`byte[]`): bytes from [`serialize`](/serialize/#serialize)

**Errors**: The bytes are damaged or were written from another type.

**Error type**: `InvalidData`.

## First example

```saqut title="first.sqt"
import { serialize, deserialize } from "serialize";

struct City {
    name : string;
    people : int;
    twin : opt<string>;
}

Result<void> work() {
    let city : City = {name = "London", people = 8800000, twin = "Berlin"};
    let data : byte[] = serialize(city);
    let back : City = deserialize<City>(data)?;
    print(back.name);
    print(back.people);
    print(back.twin ?? "none");
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
London
8800000
Berlin
```

`deserialize` cannot guess the type from the bytes, so you write it between `<` and `>`: `deserialize<City>(data)`. See [generics](/generics/).

## What can be serialized

`Serializable` is the rule for the type: numbers (also `byte` and `decimal`), `bool`, `string`, enums, structs, and arrays and [optionals](/optional/) of these. A class, a function, a channel, a lock, an atomic or a handle is refused when the program is compiled:

```saqut title="class.sqt"
import { serialize } from "serialize";

class Box {
    public value : int;

    Box(value : int) {
        this.value = value;
    }
}

int main() {
    let data : byte[] = serialize(new Box(1));
    return 0;
}
```

```text error
class.sqt:12:25: error: `Box` cannot be serialized: Box is a class (needed by `T` of `serialize`) [TypeMismatch]
  hint: only numbers, bool, string, decimal, enums, structs, arrays and opts of them can be
```

A struct or array that is reached twice is written once, and a structure that points back to itself stays that way:

```saqut title="kinds.sqt"
import { serialize, deserialize } from "serialize";

enum Color { Red, Green }

struct Node {
    name : string;
    next : opt<Node>;
}

Result<void> work() {
    let price : decimal = 19.90;
    print(deserialize<decimal>(serialize(price))?.toString());
    print(deserialize<Color>(serialize(Color.Green))? as int);
    let numbers : int[][] = [[1, 2], [3]];
    print(deserialize<int[][]>(serialize(numbers))?.length);

    let first : Node = {name = "a", next = null};
    let second : Node = {name = "b", next = first};
    first.next = second;
    let twin : Node = deserialize<Node>(serialize(first))?;
    let after : Node = twin.next else {
        return;
    };
    print(after.name);
    let around : Node = after.next else {
        return;
    };
    print(around.name);
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
19.9
1
2
b
a
```

## A cache file

A **cache** is a stored copy that saves you from computing something again.

```saqut title="cache.sqt"
import { serialize, deserialize } from "serialize";
import { readFile, writeFile } from "fs";

struct City {
    name : string;
    people : int;
}

Result<void> save(path : string, cities : City[]) {
    writeFile(path, serialize<City[]>(cities))?;
    return;
}

Result<City[]> load(path : string) {
    let data : byte[] = readFile(path)?;
    return deserialize<City[]>(data)?;
}

Result<void> work() {
    let cities : City[] = [{name = "London", people = 8800000}, {name = "Wilmslow", people = 26000}];
    save("cities.cache", cities)?;
    for (const city : City in load("cities.cache")?) {
        print(city.name + ": " + city.people.toString());
    }
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
London: 8800000
Wilmslow: 26000
```

The repository's `examples/cache.sqt` is a longer version of this.

## When the bytes are wrong

Damaged bytes and bytes written from another type give an error. They never stop the program.

```saqut title="wrong.sqt"
import { serialize, deserialize } from "serialize";

struct City {
    name : string;
}

int main() {
    let data : byte[] = serialize("just a text");
    let city : City = deserialize<City>(data) catch e {
        print(e.message);
        yield {name = "unknown"};
    };
    print(city.name);

    let broken : byte[] = serialize<City>({name = "London"});
    broken.pop();
    deserialize<City>(broken) catch e {
        print(e.message);
        yield {name = "unknown"};
    };
    return 0;
}
```

```text output
deserialize: the data was written from another type
unknown
deserialize: a length is larger than the rest of the data at byte 2
```

There is no promise across versions of a program. If you change a struct, old files are refused; make them again. Use a text format such as [JSON](/json/) for data that has to last or that other programs read.

## Exercise

Serialize an array, read it back, change the copy and check that the original stays the same.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { serialize, deserialize } from "serialize";

int main() {
    let scores : int[] = [3, 9, 4];
    let data : byte[] = serialize(scores);
    let twin : int[] = deserialize<int[]>(data) ?? [];
    twin[0] = 100;
    print(scores[0]);
    print(twin[0]);
    return 0;
}
```

```text output
3
100
```

</details>
