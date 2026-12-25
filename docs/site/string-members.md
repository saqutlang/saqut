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
    let s = "  one,two  ";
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
    let n = 42;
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

## More members

| Signature | What it gives | Fails |
|---|---|---|
| `opt<int> indexOf(part, first : int)` | first match at or after letter `first` | panic if `first` is outside `0..length` |
| `opt<int> lastIndexOf(part)` | position of the last match | |
| `int countOf(part)` | how many times, without overlaps | |
| `string replaceFirst(target, replacement)` | only the first match replaced | |
| `string repeat(count)` | the text `count` times | panic if `count` is negative |
| `string padStart(length, fill)`, `padEnd(length, fill)` | filled until it has `length` letters | |
| `string trimStart()`, `trimEnd()` | trim one side only | |
| `string[] lines()` | the lines | |
| `string[] words()` | the pieces between white space | |
| `string removePrefix(prefix)`, `removeSuffix(suffix)` | without that start or end | |
| `int compare(other)` | -1, 0 or 1 by code point order | |
| `uint codePoint()` | the number of the first letter | panic for an empty text |
| `bool isDigit()`, `isSpace()`, `isLetter()` | about the first letter; `isDigit` is ASCII only | |
| `string toUpper()`, `toLower()` | change the case by Unicode rules | |
| `string toUpper(language)`, `toLower(language)` | with `"tr"` or `"az"`, the dotted and dotless i | |
| `bool equalsIgnoreCase(other)` | equal apart from upper and lower case | |

- `string fromCodePoint(point : uint)`<br />is the reverse of `codePoint`; import it with `import { fromCodePoint } from "string";`. It panics for a number that is not a letter.

```saqut title="str.sqt"
import { fromCodePoint } from "string";

int main() {
    let s : string = "one two one";
    print(s.indexOf("one", 1) ?? -1);
    print(s.lastIndexOf("one") ?? -1);
    print(s.countOf("one"));
    print(s.replaceFirst("one", "1"));
    print("ab".repeat(3));
    print("[" + "7".padStart(3, "0") + "]");
    print("[" + "7".padEnd(3, ".") + "]");
    print("[" + "  x  ".trimStart() + "]");
    print("[" + "  x  ".trimEnd() + "]");
    print("a\nb\r\nc\n".lines().toString());
    print("  big  red dog ".words().toString());
    print("v1.0".removePrefix("v"));
    print("cat.png".removeSuffix(".png"));
    print("a".compare("b"));
    print("A".codePoint() as int);
    print(fromCodePoint(350));
    print("7".isDigit().toString());
    print(" ".isSpace().toString());
    print("ş".isLetter().toString());
    print("istanbul".toUpper());
    print("istanbul".toUpper("tr"));
    print("IĞDIR".toLower("tr"));
    print("Hi".toLower());
    print("Hi".equalsIgnoreCase("hI").toString());
    return 0;
}
```

```text output
8
8
2
1 two one
ababab
[007]
[7..]
[x  ]
[  x]
["a", "b", "c"]
["big", "red", "dog"]
1.0
cat
-1
65
Ş
true
true
true
ISTANBUL
İSTANBUL
ığdır
hi
true
```

[`decimal`](/decimal/) has its own rounding members: `floor()`, `ceil()`, `round()` and `round(digits)`.

```saqut title="dec.sqt"
int main() {
    let price : decimal = 19.955;
    print(price.floor().toString());
    print(price.ceil().toString());
    print(price.round().toString());
    print(price.round(2).toString());
    print(price.toString());
    return 0;
}
```

```text output
19
20
20
19.96
19.955
```

## Reading a number

- `Result<int> parse(text : string)`

It is written on the type: `int.parse("7")`. `byte`, `uint`, `long`, `ulong`, `double` and [`decimal`](/decimal/) have it too, each giving its own type. It fails when the text is not such a number.
