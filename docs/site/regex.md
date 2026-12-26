---
title: "regex"
description: "Find, replace and split text with regular expressions."
tableOfContents:
  maxHeadingLevel: 4
---

A **regular expression** is a short text that describes a pattern, for example "one or more digits". The `regex` module finds, replaces and splits text with such patterns.

## Reference

Names need an import from `"regex"`; methods need none.

**Error types**: an entry names the `type` of its [error](/errors/).

### compileRegex

```saqut signature
Result<Regex> compileRegex(
    pattern : string,
    flags : string
)
Result<Regex> compileRegex(pattern : string)
```

Turns a pattern into a [`Regex`](/regex/#regex).

**Parameters**

- **pattern** (`string`): the regular expression
- **flags** (`string`): letters: `i` ignores case, `m` makes `^` and `$` work at every line, `s` lets `.` match a line break

**Errors**: The pattern or a flag is invalid; the message says where.

**Error type**: `InvalidArgument` for a wrong pattern or flag, `Unsupported` for a feature that does not exist here, such as a back reference, `LimitReached` for a pattern that is too large.

### Regex

```saqut signature
struct Regex {
    ops : int[];
    first : int[];
    second : int[];
    classes : int[][];
    word : int[];
    names : string[];
    multiline : bool;
    depth : int;
}
```

A compiled pattern, made by [`compileRegex`](/regex/#compileregex). It is a plain value: a thread gets its own copy.

**Fields**

- **ops** (`int[]`): used by the module; do not change
- **first** (`int[]`): used by the module; do not change
- **second** (`int[]`): used by the module; do not change
- **classes** (`int[][]`): used by the module; do not change
- **word** (`int[]`): used by the module; do not change
- **names** (`string[]`): used by the module; do not change
- **multiline** (`bool`): used by the module; do not change
- **depth** (`int`): used by the module; do not change

#### Regex.matches

```saqut signature
bool matches(text : string)
```

Says whether the pattern is found anywhere; write `^` and `$` to ask about the whole text.

**Parameters**

- **text** (`string`): the text to search

#### Regex.find

```saqut signature
opt<Match> find(text : string)
```

The first match, or `null`.

**Parameters**

- **text** (`string`): the text to search

#### Regex.findAll

```saqut signature
Match[] findAll(text : string)
```

Every match from left to right, without overlaps.

**Parameters**

- **text** (`string`): the text to search

#### Regex.replace

```saqut signature
string replace(
    text : string,
    replacement : string
)
```

Replaces every match.

**Parameters**

- **text** (`string`): the text to search
- **replacement** (`string`): new text; `$1` is the first group, `$0` the whole match, `${name}` a named group, `$$` a dollar

#### Regex.split

```saqut signature
string[] split(text : string)
```

The pieces between the matches. Groups of the pattern are put between the pieces.

**Parameters**

- **text** (`string`): the text to search

### Match

```saqut signature
struct Match {
    text : string;
    start : int;
    end : int;
    groups : opt<string>[];
    names : string[];
}
```

One match. Positions are letters, so `text.slice(m.start, m.end) == m.text`.

**Fields**

- **text** (`string`): what was matched
- **start** (`int`): first letter of the match
- **end** (`int`): the letter after the match
- **groups** (`opt<string>[]`): the groups; `groups[0]` is the first; `null` if a group took no part
- **names** (`string[]`): the name of each group, empty for none

#### Match.group

```saqut signature
opt<string> group(name : string)
```

The text of a named group; `null` if it took no part or there is none.

**Parameters**

- **name** (`string`): name of the group

## First example

```saqut title="first.sqt"
import { compileRegex, Regex, Match } from "regex";

Result<void> work() {
    let number : Regex = compileRegex("[0-9]+")?;
    print(number.matches("room 12").toString());
    let found : Match = number.find("room 12, floor 3") else {
        print("no match");
        return;
    };
    print(found.text);
    print(found.start);
    print(found.end);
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
true
12
5
7
```

`compileRegex` turns the pattern into a `Regex` once, so that you can use it many times. It returns a [`Result`](/errors/), because a pattern can be wrong. `[0-9]+` means one or more digits.

## The pattern

The meaning of a pattern is that of Python's `re`. The most used pieces:

| Piece | Means |
|---|---|
| `.` | any character except a line break |
| `[abc]`, `[a-z]` | one of these |
| `\d`, `\w`, `\s` | a digit; a letter, digit or `_`; white space |
| `*`, `+`, `?` | zero or more, one or more, zero or one of the piece before |
| `{3}` | exactly three |
| `^`, `$` | start and end of the text |
| `a\|b` | `a` or `b` |
| `(...)` | a **group**, a part of the match you can take out |
| `(?P<name>...)` | a group with a name |

In a saQut [string](/strings/) a backslash is written twice and `{` `}` are written twice.

Back references (`\1`) and look around (`(?=...)`) do not exist. In return, a search never takes more than a bounded time for the size of the pattern and the text.

## Making a Regex

```saqut title="flags.sqt"
import { compileRegex, Regex } from "regex";

Result<void> work() {
    print(compileRegex("cat")?.matches("CAT").toString());
    print(compileRegex("cat", "i")?.matches("CAT").toString());
    print(compileRegex("^b$")?.matches("a\nb").toString());
    print(compileRegex("^b$", "m")?.matches("a\nb").toString());
    print(compileRegex("a.b")?.matches("a\nb").toString());
    print(compileRegex("a.b", "s")?.matches("a\nb").toString());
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
false
true
false
true
false
true
```

## Searching

```saqut title="groups.sqt"
import { compileRegex, Regex, Match } from "regex";

Result<void> work() {
    // in a saQut string a backslash is written twice
    let date : Regex = compileRegex("(?P<year>\\d{{4}})-(\\d\\d)(-\\d\\d)?")?;
    let found : Match = date.find("due 2026-12") else {
        return;
    };
    print(found.text);
    print(found.groups[0] ?? "-");
    print(found.groups[1] ?? "-");
    print(found.groups[2] ?? "-");
    print(found.names[0]);
    print(found.group("year") ?? "-");
    print(found.group("month") ?? "-");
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
2026-12
2026
12
-
year
2026
-
```

## Replacing and splitting

```saqut title="all.sqt"
import { compileRegex, Regex, Match } from "regex";

Result<void> work() {
    let word : Regex = compileRegex("[a-z]+")?;
    for (const found : Match in word.findAll("one, two, 3")) {
        print(found.text);
    }
    let pair : Regex = compileRegex("(\\w+)=(\\w+)")?;
    print(pair.replace("a=1 b=2", "$2:$1"));
    let comma : Regex = compileRegex("\\s*,\\s*")?;
    print(comma.split("x , y,z").toString());
    let kept : Regex = compileRegex("([+-])")?;
    print(kept.split("1+2-3").toString());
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
one
two
1:a 2:b
["x", "y", "z"]
["1", "+", "2", "-", "3"]
```

## Wrong patterns

```saqut title="bad.sqt"
import { compileRegex, Regex } from "regex";

void show(pattern : string) {
    let regex : Regex = compileRegex(pattern) catch e {
        print(e.message);
        return;
    };
    print("fine");
}

int main() {
    show("(abc");
    show("(a)\\1");
    show("a(?=b)");
    return 0;
}
```

```text output
invalid pattern at column 1: missing ')'
invalid pattern at column 4: back references are not supported
invalid pattern at column 2: look ahead and look behind are not supported
```

The repository's `examples/grep.sqt` is a small search program that prints the matching lines of a file or of the standard input and colours the matches on a [terminal](/terminal/).

## Exercise

Write a pattern that accepts a time such as `09:45` and nothing else.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { compileRegex, Regex } from "regex";

Result<void> work() {
    let time : Regex = compileRegex("^([01][0-9]|2[0-3]):[0-5][0-9]$")?;
    print(time.matches("09:45").toString());
    print(time.matches("25:00").toString());
    print(time.matches("at 09:45").toString());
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
true
false
false
```

</details>
