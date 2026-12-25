---
title: "fs"
description: "Read, write and manage files and directories."
---

The `fs` module works with files and directories. What can fail returns a [`Result`](/errors/).

## Reading

- `Result<byte[]> readFile(path : string)`
- `Result<byte[]> readFile(path : string, offset : long, size : int)`

The first reads a whole file, the second `size` bytes from position `offset`; use it to read a very large file piece by piece. To read a file a little at a time, see [open files](#open-files) below. Both give bytes; [`utf8` or `latin1`](/encoding/) turn them into text. They fail when the file cannot be read.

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

## Open files

Sometimes you do not want the whole file at once. A `File` is an open file that remembers where it is, so you can read it line by line or change one place in it.

- `struct File`
- `Result<File> openRead(path : string)`<br />an existing file, for reading
- `Result<File> openWrite(path : string)`<br />for writing: creates the file or empties it
- `Result<File> openAppend(path : string)`<br />for writing at the end; creates the file if needed
- `Result<File> openUpdate(path : string)`<br />an **existing** file for reading and writing, without emptying it. It does not create a file.

Members of `File`:

- `Result<byte[]> read(max : int)`<br />up to `max` bytes; an empty array means the end
- `Result<opt<string>> readLine()`<br />the next line without its line break; `null` at the end
- `Result<void> write(data : byte[])`
- `Result<void> seek(position : long)`, `Result<long> position()`<br />move to a byte position, or ask it
- `Result<void> truncate(size : long)`<br />cut or extend the file
- `Result<void> sync()`<br />wait until the data is on the disk
- `void close()`<br />closing twice does nothing

Close what you open: a thread that ends normally leaves its files open. If a thread dies of a panic, the files it owns are closed ([what stops when](/what-stops-when/)).

```saqut title="handle.sqt"
import { openWrite, openRead, openAppend, openUpdate, File } from "fs";

Result<void> work() {
    let out : File = openWrite("data.txt")?;
    out.write("one\ntwo\n" as byte[])?;
    out.close();

    let more : File = openAppend("data.txt")?;
    more.write("three\n" as byte[])?;
    more.close();

    let input : File = openRead("data.txt")?;
    while (true) {
        let next : opt<string> = input.readLine()?;
        let line : string = next else {
            break;
        };
        print(line);
    }
    input.close();

    let edit : File = openUpdate("data.txt")?;
    edit.seek(4)?;
    edit.write("TWO" as byte[])?;
    print(edit.position()?.toString());
    edit.seek(0)?;
    print(edit.read(7)? as string);
    edit.truncate(4)?;
    edit.sync()?;
    edit.close();

    openUpdate("missing.txt")?;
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
three
7
one
TWO
openUpdate "missing.txt": No such file or directory
```

### Locks

A **lock** keeps two programs from working on the same file at once. It only keeps out programs that also ask for the lock.

- `Result<bool> tryLock()`<br />takes the lock; `false` if someone else holds it
- `Result<void> lock()`<br />waits until it is free
- `Result<void> unlock()`

`close` releases the lock too.

```saqut title="lock.sqt"
import { openWrite, File } from "fs";

Result<void> work() {
    let first : File = openWrite("job.lock")?;
    let second : File = openWrite("job.lock")?;
    print(first.tryLock()?.toString());
    print(second.tryLock()?.toString());
    first.unlock()?;
    second.lock()?;
    print("second holds the lock");
    first.close();
    second.close();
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
second holds the lock
```

## Details, links and permissions

- `Result<FileInfo> fileInfo(path : string)`<br />size, time, permissions and kind; a symbolic link is followed
- `Result<FileInfo> linkInfo(path : string)`<br />the same about the link itself
- `struct FileInfo { size : long; modified : long; mode : int; owner : int; group : int; kind : FileKind; }`
- `enum FileKind { File, Directory, Symlink, Other }`
- `Result<void> setPermissions(path : string, mode : int)`<br />the permission bits; octal 755 is 493
- `bool isExecutable(path : string)`
- `Result<void> setModifiedTime(path : string, milliseconds : long)`
- `Result<void> symlink(target : string, path : string)`<br />a **symbolic link**: a file that points to another path
- `Result<void> hardLink(target : string, path : string)`<br />a second name for the same file
- `Result<string> readLink(path : string)`<br />where the link points
- `Result<string> realPath(path : string)`<br />the full path without links, `.` and `..`

```saqut title="info.sqt"
import { writeFile, fileInfo, linkInfo, setPermissions, isExecutable, setModifiedTime, modifiedTime, symlink, hardLink, readLink, realPath, FileInfo, FileKind } from "fs";
import { basename } from "path";

Result<void> work() {
    writeFile("run.sh", "#!/bin/sh\n" as byte[])?;
    print(isExecutable("run.sh").toString());
    setPermissions("run.sh", 493)?; // 493 is octal 755
    print(isExecutable("run.sh").toString());

    setModifiedTime("run.sh", 0)?;
    print(modifiedTime("run.sh")?.toString());

    symlink("run.sh", "link")?;
    hardLink("run.sh", "second")?;
    let target : FileInfo = fileInfo("link")?;
    let link : FileInfo = linkInfo("link")?;
    print((target.kind == FileKind.File).toString());
    print((link.kind == FileKind.Symlink).toString());
    print(target.size.toString());
    print(target.mode);
    print(readLink("link")?);
    print(basename(realPath("link")?));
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
0
true
true
10
493
run.sh
run.sh
```

## More directory and file tools

- `Result<void> mkdirAll(path : string)`<br />also makes the missing parents; no error if it exists
- `Result<string> createTempFile(prefix : string)`, `Result<string> createTempDirectory(prefix : string)`<br />a new private one in the temporary directory; you remove it yourself
- `Result<void> writeFileAtomic(path : string, data : byte[])`<br />replaces the content so that a reader never sees half a file
- `Result<DiskSpace> diskSpace(path : string)`<br />`struct DiskSpace { total : long; available : long; }`, in bytes
- `Result<void> copyDirectory(from_ : string, to : string)`<br />copies a whole directory. `to` must **not** exist yet; an existing target is refused.
- `Result<string[]> glob(pattern : string)`<br />paths matching a pattern: `*` any letters of one name, `?` one letter, `[a-z]` one of a set, `**` any number of directories

```saqut title="more.sqt"
import { mkdirAll, createTempFile, createTempDirectory, writeFileAtomic, diskSpace, copyDirectory, glob, readFile, removeFile, removeAll, DiskSpace } from "fs";

Result<void> work() {
    mkdirAll("site/posts/2026")?;
    writeFileAtomic("site/posts/a.md", "A" as byte[])?;
    writeFileAtomic("site/posts/2026/b.md", "B" as byte[])?;
    print(glob("site/**/*.md")?.join(", "));
    print(glob("site/posts/?.md")?.join(", "));

    copyDirectory("site", "backup")?;
    print(readFile("backup/posts/a.md")? as string);
    copyDirectory("site", "backup") catch e {
        print(e.message);
    };

    let file : string = createTempFile("note-")?;
    let folder : string = createTempDirectory("work-")?;
    print((file != folder).toString());
    removeFile(file)?;
    removeAll(folder)?;

    let space : DiskSpace = diskSpace(".")?;
    print((space.available <= space.total).toString());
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
site/posts/2026/b.md, site/posts/a.md
site/posts/a.md
A
copyDirectory "backup": the destination exists already
true
true
```

## Watching for changes

- `Result<channel<FileChange>> watch(path : string)`<br />changes of a directory (or a file) as they happen
- `struct FileChange { path : string; oldPath : opt<string>; kind : FileChangeKind; }`<br />`oldPath` is the old name of a `Renamed`
- `enum FileChangeKind { Created, Changed, Removed, Renamed, Overflow }`<br />`Overflow` means changes were lost; look at the directory again

Only the directory itself is watched, not inside its subdirectories. Close the channel to stop.

```saqut title="watch.sqt"
import { watch, writeFile, removeFile, mkdir, FileChange, FileChangeKind } from "fs";

Result<void> work() {
    mkdir("inbox")?;
    let changes : channel<FileChange> = watch("inbox")?;
    writeFile("inbox/a.txt", "x" as byte[])?;
    removeFile("inbox/a.txt")?;
    for (const change : FileChange in changes) {
        if (change.kind == FileChangeKind.Created) {
            print("created " + change.path);
        }
        if (change.kind == FileChangeKind.Removed) {
            print("removed " + change.path);
            break;
        }
    }
    changes.close();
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
created inbox/a.txt
removed inbox/a.txt
```

## Limits on paths

Linux allows 255 bytes for one name and 4096 for a whole path. A longer path makes `existsFile` give `false` and the others return an error. A path containing a zero byte is refused with an error.

Next: a small program that keeps a [to-do list](/todo-list/) in a file.
