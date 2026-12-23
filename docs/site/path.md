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
