---
title: "path"
description: "Work with file path texts."
---

The `path` module works on the **text** of paths. It does not look at the disk.

- `string join(parts : string[])`<br />joins parts into one path
- `string normalize(path : string)`<br />tidies a path
- `string dirname(path : string)`<br />the directory part
- `string basename(path : string)`<br />the last part
- `string extension(path : string)`<br />the extension with its dot: `.txt`; `a.tar.gz` gives `.gz`, `.bashrc` gives the empty text
- `bool isAbsolute(path : string)`<br />does it start at the root
- `string separator()`<br />the character between parts

None of them returns a `Result`.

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

- `string[] split(path : string)`<br />the names one by one; a leading `/` is its own piece
- `Result<string> relative(from_ : string, to : string)`<br />the way from one directory to another, by the text alone
- `string stem(path : string)`<br />the last name without its extension
- `string withExtension(path : string, extension_ : string)`<br />another extension; an empty one removes it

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
