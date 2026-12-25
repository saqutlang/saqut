---
title: "regex"
description: "Find, replace and split text with regular expressions."
---

A **regular expression** is a short text that describes a pattern, for example "one or more digits". The `regex` module finds, replaces and splits text with such patterns.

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

- `Result<Regex> compileRegex(pattern : string)`
- `Result<Regex> compileRegex(pattern : string, flags : string)`

The flags are letters: `i` ignores upper and lower case, `m` makes `^` and `$` work at every line, `s` lets `.` match a line break.

A `Regex` is a plain value; a thread gets its own copy.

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

- `bool matches(text : string)`<br />is the pattern found anywhere in the text; use `^` and `$` to ask about the whole
- `opt<Match> find(text : string)`<br />the first match, or `null`
- `Match[] findAll(text : string)`<br />every match from left to right, without overlaps

A `Match` has these fields:

- `text : string`<br />what was matched
- `start : int`, `end : int`<br />positions in letters, as `slice` counts them
- `groups : opt<string>[]`<br />the groups; `groups[0]` is the first; a group that took no part is `null`
- `names : string[]`<br />the name of each group, empty for none

and one member:

- `opt<string> group(name : string)`<br />the group with this name, or `null`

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

- `string replace(text : string, replacement : string)`<br />every match replaced
- `string[] split(text : string)`<br />the pieces between the matches

In the replacement, `$1` is the first group, `$0` the whole match, `$name` or `${name}` a named group and `$$` a dollar. When the pattern of `split` has groups, their text is put between the pieces.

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
