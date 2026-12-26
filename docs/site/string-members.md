---
title: "string"
description: "Every member of the string type."
tableOfContents:
  maxHeadingLevel: 4
---

All members of `string`. Positions count letters (code points) from 0. No member changes the string. [String operations](/strings/) introduces them.

## Reference

Members of `string` need no import. The exception is [`fromCodePoint`](/string-members/#fromcodepoint).

Two more members are part of the language:

- `length : int`: the number of letters.
- `byteLength : int`: the number of bytes.

[`join`](/array-members/#join) belongs to `string[]`.

**Error types**: an entry names the `type` of its [error](/errors/).

### at

```saqut signature
string at(index : int)
```

Gives one letter as a string.

**Parameters**

- **index** (`int`): position of the letter

**Errors**: Panics if `index` is out of range.

### slice

```saqut signature
string slice(start : int, stop : int)
```

Gives the letters from `start` up to, not including, `stop` as a new string.

**Parameters**

- **start** (`int`): first letter taken
- **stop** (`int`): first letter not taken

**Errors**: Panics unless `0 <= start <= stop <= length`.

### split

```saqut signature
string[] split(separator : string)
```

Cuts the text at every `separator` and gives the pieces. An empty separator gives one piece per letter. Splitting an empty text gives one empty piece.

**Parameters**

- **separator** (`string`): where to cut

### indexOf

```saqut signature
opt<int> indexOf(part : string)
opt<int> indexOf(part : string, first : int)
```

Gives the position of the first `part`, or `null` if it is not there. The second form starts looking at letter `first`. An empty `part` is found where the search starts.

**Parameters**

- **part** (`string`): text to look for
- **first** (`int`): letter to start at

**Errors**: The second form panics if `first` is outside `0..length`.

### lastIndexOf

```saqut signature
opt<int> lastIndexOf(part : string)
```

Gives the position of the last `part`, or `null`. An empty `part` is found at the end.

**Parameters**

- **part** (`string`): text to look for

### contains

```saqut signature
bool contains(part : string)
```

Says whether `part` occurs in the text.

**Parameters**

- **part** (`string`): text to look for

### startsWith

```saqut signature
bool startsWith(prefix : string)
```

Says whether the text begins with `prefix`.

**Parameters**

- **prefix** (`string`): the expected start

### endsWith

```saqut signature
bool endsWith(suffix : string)
```

Says whether the text ends with `suffix`.

**Parameters**

- **suffix** (`string`): the expected end

### replace

```saqut signature
string replace(
    target : string,
    replacement : string
)
```

Replaces every `target` with `replacement`. An empty `target` changes nothing.

**Parameters**

- **target** (`string`): text to replace
- **replacement** (`string`): new text

### replaceFirst

```saqut signature
string replaceFirst(
    target : string,
    replacement : string
)
```

Replaces only the first `target`. An empty `target` changes nothing.

**Parameters**

- **target** (`string`): text to replace
- **replacement** (`string`): new text

### trim

```saqut signature
string trim()
```

Removes spaces, tabs and line breaks (ASCII only) from both ends.

### trimStart

```saqut signature
string trimStart()
```

Like [`trim`](/string-members/#trim), at the start only.

### trimEnd

```saqut signature
string trimEnd()
```

Like [`trim`](/string-members/#trim), at the end only.

### toUpper

```saqut signature
string toUpper()
string toUpper(language : string)
```

Gives the text in upper case by Unicode rules; one letter may become two (`ß` gives `SS`). With `"tr"` or `"az"`, `i` becomes `İ`.

**Parameters**

- **language** (`string`): `"tr"` or `"az"`; any other code gives the general rules

### toLower

```saqut signature
string toLower()
string toLower(language : string)
```

Gives the text in lower case by Unicode rules. With `"tr"` or `"az"`, `I` becomes `ı`.

**Parameters**

- **language** (`string`): `"tr"` or `"az"`; any other code gives the general rules

### parse

```saqut signature
Result<byte> parse(
    type : byte,
    text : string
)
Result<int> parse(type : int, text : string)
Result<uint> parse(
    type : uint,
    text : string
)
Result<long> parse(
    type : long,
    text : string
)
Result<ulong> parse(
    type : ulong,
    text : string
)
Result<double> parse(
    type : double,
    text : string
)
Result<decimal> parse(
    type : decimal,
    text : string
)
```

Reads a number from text. It is written on the type: `int.parse("7")`. `double` also takes a point and an exponent. Spaces and a leading `+` are not accepted.

**Parameters**

- **type**: the type before the dot
- **text** (`string`): the text to read

**Errors**: The text is not such a number, or the number does not fit the type. `decimal` also fails with more than 18 digits after the point.

**Error type**: `InvalidData`.

### toString

```saqut signature
string toString()
string toString()
string toString()
string toString()
string toString()
string toString()
string toString()
string toString()
string toString()
```

Gives the value as text, the same as `as string`; a `bool` gives `true` or `false`. It exists for the number types, `bool` and `string`.

### countOf

```saqut signature
int countOf(part : string)
```

Counts how many times `part` occurs, without overlaps: `"aaaa"` holds `"aa"` twice. An empty `part` counts 0.

**Parameters**

- **part** (`string`): text to count

### repeat

```saqut signature
string repeat(count : int)
```

Gives the text `count` times in a row.

**Parameters**

- **count** (`int`): how many times

**Errors**: Panics if `count` is negative.

### padStart

```saqut signature
string padStart(length : int, fill : string)
```

Puts `fill` before the text until it has `length` letters. A text that is long enough, or an empty `fill`, leaves it unchanged.

**Parameters**

- **length** (`int`): wanted number of letters
- **fill** (`string`): text to add

### padEnd

```saqut signature
string padEnd(length : int, fill : string)
```

Like [`padStart`](/string-members/#padstart), but adds after the text.

**Parameters**

- **length** (`int`): wanted number of letters
- **fill** (`string`): text to add

### lines

```saqut signature
string[] lines()
```

Gives the lines without their line breaks. A break at the very end adds no line; an empty text has no line.

### words

```saqut signature
string[] words()
```

Gives the pieces between white space. No piece is empty.

### removePrefix

```saqut signature
string removePrefix(prefix : string)
```

Gives the text without `prefix`; if it does not start with it, the text itself.

**Parameters**

- **prefix** (`string`): the start to drop

### removeSuffix

```saqut signature
string removeSuffix(suffix : string)
```

Gives the text without `suffix`; if it does not end with it, the text itself.

**Parameters**

- **suffix** (`string`): the end to drop

### compare

```saqut signature
int compare(other : string)
```

Gives -1, 0 or 1: this text comes before `other`, equals it, or comes after it. The order is by code point, not by the alphabet of a language.

**Parameters**

- **other** (`string`): the text to compare with

### codePoint

```saqut signature
uint codePoint()
```

Gives the number of the first letter.

**Errors**: Panics for an empty text.

### fromCodePoint

```saqut signature
string fromCodePoint(point : uint)
```

Gives the letter with this number; the reverse of [`codePoint`](/string-members/#codepoint). It needs `import { fromCodePoint } from "string";`.

**Parameters**

- **point** (`uint`): the number of the letter

**Errors**: Panics for a number that is not a letter (a surrogate or above U+10FFFF).

### isDigit

```saqut signature
bool isDigit()
```

Says whether the first letter is an ASCII digit, 0 to 9. `false` for an empty text.

### isSpace

```saqut signature
bool isSpace()
```

Says whether the first letter is white space, including Unicode spaces that [`trim`](/string-members/#trim) does not remove. `false` for an empty text.

### equalsIgnoreCase

```saqut signature
bool equalsIgnoreCase(other : string)
```

Says whether two texts differ only in upper and lower case. No language rules apply: the Turkish `İ` and `ı` do not equal `i`.

**Parameters**

- **other** (`string`): the text to compare with

### isLetter

```saqut signature
bool isLetter()
```

Says whether the first letter is a letter of any alphabet. `false` for digits, marks and an empty text.

### floor

```saqut signature
decimal floor()
```

Rounds a [`decimal`](/decimal/) down.

### ceil

```saqut signature
decimal ceil()
```

Rounds a `decimal` up.

### round

```saqut signature
decimal round()
decimal round(digits : int)
```

Rounds a `decimal` to the nearest, halves away from zero. With `digits`, keeps that many digits after the point.

**Parameters**

- **digits** (`int`): digits to keep, 0 to 18; outside that the nearer bound counts

## Examples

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
