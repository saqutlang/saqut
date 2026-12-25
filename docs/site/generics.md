---
title: "Generics"
description: "Generics let one function or type work with many types."
---

A **generic** function or type is written once with a placeholder type, such as `T`, and used with many real types.

```saqut title="first.sqt"
T firstOf<T>(items : T[]) {
    return items[0];
}

int main() {
    let numbers : int[] = [4, 5];
    let words : string[] = ["a", "b"];
    print(firstOf(numbers));
    print(firstOf(words));
    return 0;
}
```

```text output
4
a
```

## Line by line

`firstOf<T>` declares the placeholder. In `firstOf(numbers)` the compiler sees that `T` is `int`; you do not write it. The compiler makes a separate version for every type used.

`T` is worked out from the arguments, also from an array written directly in the call, as in `firstOf([1, 2])`. A generic class works the same way: `new Box(7)` is a `Box<int>`. You may still write the type yourself, as in `new Box<int>(7)`.

## Constraints

Nothing is known about a bare `T`, so you cannot compare two of them. A **constraint** states what `T` must be able to do:

| Constraint | Allows | Types |
|---|---|---|
| `Equatable` | `==`, `!=` | numbers, text, `bool`, enums |
| `Comparable` | `<`, `>` and equality | numbers, text |

```saqut title="constraint.sqt"
T largest<T : Comparable>(items : T[]) {
    let best : T = items[0];
    for (const item : T in items) {
        if (item > best) {
            best = item;
        }
    }
    return best;
}

int main() {
    let numbers : int[] = [3, 9, 4];
    let words : string[] = ["pear", "apple"];
    print(largest(numbers));
    print(largest(words));
    return 0;
}
```

```text output
9
pear
```

## Generic types

```saqut title="types.sqt"
struct Pair<A, B> {
    first : A;
    second : B;
}

class Box<T> {
    private value : T;

    Box(value : T) {
        this.value = value;
    }

    public T get() {
        return this.value;
    }
}

int main() {
    let p : Pair<string, int> = {first = "age", second = 30};
    let b = new Box(7);
    print(p.first);
    print(p.second);
    print(b.get());
    return 0;
}
```

```text output
age
30
7
```

## Writing the type yourself

The compiler works out `T` from the arguments. When there is no argument that shows it, write it between `<` and `>` after the function name. `deserialize<City>(data)` from the [`serialize`](/serialize/) module is such a call.

```saqut title="explicit.sqt"
import { serialize, deserialize } from "serialize";

T[] emptyList<T>() {
    let list : T[] = [];
    return list;
}

int main() {
    let names : string[] = emptyList<string>();
    names.push("Ada");
    let data : byte[] = serialize<string[]>(names);
    let back : string[] = deserialize<string[]>(data) ?? emptyList<string>();
    print(back.toString());
    return 0;
}
```

```text output
["Ada"]
```

`Serializable` is a third constraint: numbers, `bool`, text, `decimal`, enums, structs, arrays and optionals of them. Classes, functions, channels, locks and atomics are not serializable.

```saqut title="serializable.sqt"
import { serialize } from "serialize";

int sizeOf<T : Serializable>(value : T) {
    return serialize(value).length;
}

int main() {
    print(sizeOf<int[]>([1, 2, 3]) > 0);
    return 0;
}
```

```text output
true
```

## Common mistake

```saqut title="noconstraint.sqt"
bool same<T>(a : T, b : T) {
    return a == b;
}

int main() {
    print(same(1, 2).toString());
    return 0;
}
```

```text error
noconstraint.sqt:2:12: error: operator `==` cannot be applied to T [InvalidOperandType]
hint: declare `T : Equatable`
```

## Exercise

Count how many elements of an array equal a given value, for any type that can be compared.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int countEqual<T : Equatable>(items : T[], wanted : T) {
    let found = 0;
    for (const item : T in items) {
        if (item == wanted) {
            found += 1;
        }
    }
    return found;
}

int main() {
    let numbers : int[] = [1, 2, 1];
    let words : string[] = ["a", "b"];
    print(countEqual(numbers, 1));
    print(countEqual(words, "c"));
    return 0;
}
```

```text output
2
0
```

</details>

Next: [modules](/modules/).
