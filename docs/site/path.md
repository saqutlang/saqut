---
title: "path"
description: "Work with file path texts."
tableOfContents:
  maxHeadingLevel: 4
---

The `path` module works on the **text** of paths. It does not look at the disk.

Only `relative` returns a `Result`.

## Reference

Every name needs an import from `"path"`. None looks at the disk and only [`relative`](/path/#relative) can fail.

**Error types**: an entry names the `type` of its [error](/errors/).

### join

```saqut signature
string join(parts : string[])
```

Puts the parts together with `/` and normalizes. Empty parts are skipped; an absolute part drops what came before.

**Parameters**

- **parts** (`string[]`): the parts

### dirname

```saqut signature
string dirname(path : string)
```

Everything before the last name; `.` if there is nothing.

**Parameters**

- **path** (`string`): the path text

### basename

```saqut signature
string basename(path : string)
```

The last name of the path.

**Parameters**

- **path** (`string`): the path text

### extension

```saqut signature
string extension(path : string)
```

The extension with its dot: `.gz` for `a.tar.gz`; empty for `.bashrc`.

**Parameters**

- **path** (`string`): the path text

### separator

```saqut signature
string separator()
```

The character between the parts, `/`.

### isAbsolute

```saqut signature
bool isAbsolute(path : string)
```

Says whether the path starts at the root.

**Parameters**

- **path** (`string`): the path text

### normalize

```saqut signature
string normalize(path : string)
```

Tidies a path: repeated `/` and `.` go away, `name/..` cancels. A final `/` stays; a path that cancels out is `.`.

**Parameters**

- **path** (`string`): the path text

### split

```saqut signature
string[] split(path : string)
```

The names one by one; a leading `/` is its own piece.

**Parameters**

- **path** (`string`): the path text

### relative

```saqut signature
Result<string> relative(
    from_ : string,
    to : string
)
```

The way from one directory to another, by the text alone: from `a/b` to `a/c` is `../c`.

**Parameters**

- **from_** (`string`): starting directory
- **to** (`string`): target

**Errors**: One path is absolute and the other is not, or a name behind `..` is not known.

**Error type**: `InvalidArgument`.

### stem

```saqut signature
string stem(path : string)
```

The last name without its extension: `b.tar` for `a/b.tar.gz`.

**Parameters**

- **path** (`string`): the path text

### withExtension

```saqut signature
string withExtension(
    path : string,
    extension_ : string
)
```

The path with another extension.

**Parameters**

- **path** (`string`): the path text
- **extension_** (`string`): new extension, with or without the dot; empty removes it

## First example

```saqut title="use.sqt"
import { join, dirname, basename, extension, isAbsolute, separator, normalize } from "path";

int main() {
    let file : string = join(["photos", "2026", "cat.png"]);
    print(file);
    print(dirname(file));
    print(basename(file));
    print(extension(file));
    print(isAbsolute(file).toString());
    print(normalize("photos/../photos/cat.png"));
    print(separator());
    return 0;
}
```

```text output
photos/2026/cat.png
photos/2026
cat.png
.png
false
photos/cat.png
/
```

## Splitting and changing names

```saqut title="more.sqt"
import { split, relative, stem, withExtension } from "path";

Result<void> work() {
    print(split("/a/b/c.txt").join(" | "));
    print(relative("a/b", "a/c")?);
    print(stem("a/b.tar.gz"));
    print(withExtension("photos/cat.png", "jpg"));
    print(withExtension("photos/cat.png", ""));
    relative("/a", "b")?;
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
/ | a | b | c.txt
../c
b.tar
photos/cat.jpg
photos/cat
relative "/a" to "b": one path is absolute and the other is not
```
