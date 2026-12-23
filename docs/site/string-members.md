---
title: "string"
description: "Every member of the string type."
---

All members of `string`. Positions count letters (code points) from 0. No member changes the string. [String operations](/strings/) introduces them.

| Signature | What it gives | Fails |
|---|---|---|
| `length : int` | number of letters | |
| `byteLength : int` | number of bytes | |
| `string at(index : int)` | one letter | panic if the index is out of range |
| `string slice(start : int, stop : int)` | letters from `start` up to `stop` | panic unless `0 <= start <= stop <= length` |
| `opt<int> indexOf(part : string)` | position of the first match, or `null` | |
| `bool contains(part : string)` | whether it occurs | |
| `bool startsWith(prefix : string)` | | |
| `bool endsWith(suffix : string)` | | |
| `string[] split(separator : string)` | the pieces; an empty separator gives letters | |
| `string replace(target : string, replacement : string)` | every match replaced; an empty target changes nothing | |
| `string trim()` | without spaces, tabs and line breaks at the ends | |

```saqut title="read.sqt"
int main() {
    let s : string = "  one,two  ";
    let t : string = s.trim();
    print(t);
    print(t.length);
    print(t.byteLength);
    print(t.at(0));
    print(t.slice(0, 3));
    print(t.indexOf("two") ?? -1);
    print(t.contains(",").toString());
    print(t.startsWith("one").toString());
    print(t.endsWith("two").toString());
    return 0;
}
```

```text output
one,two
7
7
o
one
4
true
true
true
```

```saqut title="build.sqt"
int main() {
    let parts : string[] = "a-b-c".split("-");
    print(parts.toString());
    print(parts.join("+"));
    print("aaa".replace("a", "b"));
    print("abc".split("").toString());
    let n : int = 42;
    print(n.toString());
    let r : Result<int> = int.parse("7");
    print(r ?? 0);
    return 0;
}
```

```text output
["a", "b", "c"]
a+b+c
bbb
["a", "b", "c"]
42
7
```

`join` is a member of `string[]`.

## Reading a number

- `Result<int> parse(text : string)`

It is written on the type: `int.parse("7")`. `byte`, `uint`, `long`, `ulong`, `double` and [`decimal`](/decimal/) have it too, each giving its own type. It fails when the text is not such a number.
