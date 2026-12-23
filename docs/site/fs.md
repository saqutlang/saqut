---
title: "fs"
description: "Read, write and manage files and directories."
---

The `fs` module works with files and directories. What can fail returns a [`Result`](/errors/).

## Reading

- `Result<byte[]> readFile(path : string)`
- `Result<byte[]> readFile(path : string, offset : long, size : int)`

The first reads a whole file, the second `size` bytes from position `offset`; use it to read a very large file piece by piece. There are no open file handles. Both give bytes; [`utf8` or `latin1`](/encoding/) turn them into text. They fail when the file cannot be read.

```saqut title="read.sqt"
import { readFile, writeFile } from "fs";
import { encode, decode } from "utf8";

Result<void> work() {
    writeFile("notes.txt", encode("hello, file"))?;

    let all : byte[] = readFile("notes.txt")?;
    print(decode(all)?);

    let offset : long = 7;
    let part : byte[] = readFile("notes.txt", offset, 4)?;
    print(decode(part)?);
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    readFile("missing.txt") catch e {
        print(e.message);
        yield [];
    };
    return 0;
}
```

```text output
hello, file
file
readFile "missing.txt": No such file or directory
```

The offset is a `long`, so keep it in a `long` variable.

## Writing

- `Result<void> writeFile(path : string, data : byte[])`<br />writes the file: creates it if missing, replaces the content if it exists
- `Result<void> appendFile(path : string, data : byte[])`<br />adds data at the end; creates the file if missing
- `Result<void> createFile(path : string)`<br />creates a file; an error if it already exists
- `Result<void> copyFile(from_ : string, to : string)`<br />copies a file, overwriting the target
- `Result<void> renameFile(from_ : string, to : string)`<br />renames a file, overwriting the target
- `Result<void> removeFile(path : string)`<br />deletes a file

Each fails when the operation cannot be done. `Result<void>` is a result that carries no value, only success or the error.

In a function that returns `Result<void>`, `return;` means success. A call can handle the error as a statement: `f() catch e { ... };`. There is no value to replace, so `??` and `yield` are not used with it.

```saqut title="write.sqt"
import { writeFile, appendFile, createFile, readFile } from "fs";
import { encode, decode } from "utf8";

Result<void> save() {
    writeFile("log.txt", encode("first\n"))?;
    appendFile("log.txt", encode("second\n"))?;
    print(decode(readFile("log.txt")?)?);
    return;
}

int main() {
    save() catch e {
        print(e.message);
    };
    createFile("log.txt") catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
first
second

createFile "log.txt": File exists
```

## Asking about a path

- `bool existsFile(path : string)`<br />is there a file or directory with this name
- `bool isFile(path : string)`<br />is it a file
- `bool isDirectory(path : string)`<br />is it a directory
- `Result<bool> isEmpty(path : string)`<br />is the file or directory empty
- `Result<long> fileSize(path : string)`<br />size in bytes
- `Result<long> modifiedTime(path : string)`<br />time of the last change, in Unix milliseconds

The `bool` functions do not fail; the others fail when the path cannot be examined.

```saqut title="info.sqt"
import { writeFile, existsFile, isFile, isDirectory, fileSize } from "fs";
import { encode } from "utf8";

int main() {
    writeFile("notes.txt", encode("12345")) catch e {
        print(e.message);
    };
    if (existsFile("notes.txt")) {
        let size : long = fileSize("notes.txt") ?? 0;
        print(size.toString());
    }
    print(isFile("notes.txt").toString());
    print(isDirectory("notes.txt").toString());
    return 0;
}
```

```text output
5
true
false
```

## Directories

- `Result<string[]> list(path : string)`<br />the names (not paths) in a directory, sorted
- `Result<string[]> walk(path : string)`<br />the full paths of everything below, at any depth; it does not follow symbolic links
- `Result<void> mkdir(path : string)`<br />creates one directory; an error if the parent is missing or the name exists
- `Result<void> rmdir(path : string)`<br />removes an empty directory
- `Result<void> removeAll(path : string)`<br />removes a directory with its contents

`rmdir` fails on a directory that is not empty.

```saqut title="dirs.sqt"
import { mkdir, writeFile, list, walk, rmdir, removeAll } from "fs";
import { encode } from "utf8";

Result<void> work() {
    mkdir("out")?;
    mkdir("out/images")?;
    writeFile("out/a.txt", encode("a"))?;
    writeFile("out/images/b.txt", encode("b"))?;

    print(list("out")?.join(", "));
    print(walk("out")?.join(", "));

    rmdir("out") catch e {
        print(e.message);
    };
    removeAll("out")?;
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
a.txt, images
out/a.txt, out/images, out/images/b.txt
rmdir "out": Directory not empty
```

`removeAll` deletes everything below the path without asking. Give it only a directory your program made.

## Limits on paths

Linux allows 255 bytes for one name and 4096 for a whole path. A longer path makes `existsFile` give `false` and the others return an error. A path containing a zero byte is refused with an error.

Next: a small program that keeps a [to-do list](/todo-list/) in a file.
