---
title: "fs"
description: "Read, write and manage files and directories."
tableOfContents:
  maxHeadingLevel: 4
---

The `fs` module works with files and directories. What can fail returns a [`Result`](/errors/).

## Quick answers

| I want to… | Use |
|---|---|
| read / write a whole file | [`readFile`](/fs/#readfile), [`writeFile`](/fs/#writefile) |
| add to the end | [`appendFile`](/fs/#appendfile), [`openAppend`](/fs/#openappend) |
| read line by line | [`openRead`](/fs/#openread), [`File.readLine`](/fs/#filereadline) |
| go to a place in an open file | [`File.seek`](/fs/#fileseek) |
| see whether a file exists | [`existsFile`](/fs/#existsfile) |
| list a directory | [`list`](/fs/#list), [`walk`](/fs/#walk) |
| remove / rename | [`removeFile`](/fs/#removefile), [`renameFile`](/fs/#renamefile) |

### Read or write a whole file

A file holds **bytes** (`byte[]`). `text as byte[]` turns text into bytes; `bytes as string` turns bytes into text.

```saqut title="whole.sqt"
import { writeFile, readFile } from "fs";

Result<void> work() {
    writeFile("note.txt", "hello\n" as byte[])?;
    let bytes : byte[] = readFile("note.txt")?;
    print((bytes as string).trim());
    return;
}

int main() {
    work() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
hello
```

### Keep a file open

`openAppend` adds to the end, piece by piece. `readLine` gives one line at a time, and `null` at the end. `defer` closes the file however the block ends (new in 2.0.1).

```saqut title="open.sqt"
import { openAppend, openRead, File } from "fs";

Result<void> add() {
    let out : File = openAppend("log.txt")?;
    defer out.close();
    out.write("first\n" as byte[])?;
    out.write("second\n" as byte[])?;
    return;
}

Result<void> show() {
    let input : File = openRead("log.txt")?;
    defer input.close();
    while (true) {
        let next : opt<string> = input.readLine()?;
        let line : string = next else {
            break;
        };
        print(line);
    }
    return;
}

int main() {
    add() catch e {
        print(e.message);
        return 1;
    };
    show() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
first
second
```

### Read the same file again

Linux keeps facts about a running program in files under `/proc`. This program opens its own status file once and goes back to the start with `seek(0)` each time, to watch `VmRSS`, the memory it holds.

```saqut fragment title="watch.sqt"
import { openRead, File } from "fs";
import { sleep } from "thread";

Result<string> memory(status : File) {
    status.seek(0)?;
    while (true) {
        let next : opt<string> = status.readLine()?;
        let line : string = next else {
            break;
        };
        if (line.startsWith("VmRSS:")) {
            return line;
        }
    }
    return Error("no VmRSS line");
}

Result<void> watch() {
    let status : File = openRead("/proc/self/status")?;
    defer status.close();
    for (let i : int = 0; i < 3; i += 1) {
        print(memory(status)?);
        sleep(200);
    }
    return;
}

int main() {
    watch() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

One run printed (your numbers will differ):

```text
VmRSS:	   79456 kB
VmRSS:	   79476 kB
VmRSS:	   79476 kB
```

For another program, open `/proc/<pid>/status` with its process number. This works for programs of the same user.

## Reference

Every name the `fs` module exports. Methods need no import. Where an entry lists **Errors** as "the system refuses", the cause is in the message, for example a missing file or a missing permission.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### readFile

```saqut signature
Result<byte[]> readFile(path : string)
Result<byte[]> readFile(
    path : string,
    offset : long,
    size : int
)
```

Reads a whole file, or `size` bytes from `offset`. Fewer bytes come at the end of the file, none behind it.

**Parameters**

- **path** (`string`): the file
- **offset** (`long`): where to start, in bytes, 0 or more
- **size** (`int`): how many bytes at most, 0 or more

**Returns**: the bytes.

**Errors**: The system refuses, or `offset` or `size` is negative.

**Error type**: `InvalidArgument` for a negative `offset` or `size`; otherwise the system's reason.

### writeFile

```saqut signature
Result<void> writeFile(
    path : string,
    data : byte[]
)
```

Writes a file: creates it, or replaces its content. An existing file keeps its permissions.

**Parameters**

- **path** (`string`): the file
- **data** (`byte[]`): the new content

**Errors**: The system refuses.

**Error type**: The system's reason.

### appendFile

```saqut signature
Result<void> appendFile(
    path : string,
    data : byte[]
)
```

Adds data at the end of a file; creates the file if it is missing.

**Parameters**

- **path** (`string`): the file
- **data** (`byte[]`): the bytes to add

**Errors**: The system refuses.

**Error type**: The system's reason.

### existsFile

```saqut signature
bool existsFile(path : string)
```

Is there a file or a directory with this name?

**Parameters**

- **path** (`string`): the path

**Returns**: `true` or `false`.

### isFile

```saqut signature
bool isFile(path : string)
```

Is it a file?

**Parameters**

- **path** (`string`): the path

**Returns**: `true` or `false`.

### isDirectory

```saqut signature
bool isDirectory(path : string)
```

Is it a directory?

**Parameters**

- **path** (`string`): the path

**Returns**: `true` or `false`.

### File

```saqut signature
struct File {
    id : long;
    path : string;
}
```

An open file that remembers where it is. Close it when you are done.

**Fields**

- **id** (`long`): the number the library uses; do not change it
- **path** (`string`): the path it was opened with

#### File.read

```saqut signature
Result<byte[]> read(max : int)
```

Reads the next bytes.

**Parameters**

- **max** (`int`): the largest number of bytes, at least 1

**Returns**: the bytes; an empty array at the end of the file.

**Errors**: The value of `max` is below 1, the file is closed, or the system refuses.

**Error type**: `InvalidArgument` for a bad `max`, `Closed` for a closed file; otherwise the system's reason.

#### File.readLine

```saqut signature
Result<opt<string>> readLine()
```

Reads the next line without its `\n`. A `\r` before it stays.

**Returns**: the line, or `null` at the end of the file.

**Errors**: The file is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.write

```saqut signature
Result<void> write(data : byte[])
```

Writes all of the data at the current position.

**Parameters**

- **data** (`byte[]`): the bytes

**Errors**: The file was opened only for reading or is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.seek

```saqut signature
Result<void> seek(position : long)
```

Moves to a position. It may be beyond the end.

**Parameters**

- **position** (`long`): bytes from the start, 0 or more

**Errors**: The position is negative, or the file is closed.

**Error type**: `InvalidArgument` for a negative number, `Closed` for a closed file; otherwise the system's reason.

#### File.position

```saqut signature
Result<long> position()
```

Asks where the next read or write happens.

**Returns**: bytes from the start.

**Errors**: The file is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.truncate

```saqut signature
Result<void> truncate(size : long)
```

Cuts or extends (with zeros) the file. The position does not move.

**Parameters**

- **size** (`long`): the new size in bytes, 0 or more

**Errors**: The size is negative, the file is closed, or the system refuses.

**Error type**: `InvalidArgument` for a negative number, `Closed` for a closed file; otherwise the system's reason.

#### File.sync

```saqut signature
Result<void> sync()
```

Waits until the written data is on the disk.

**Errors**: The file is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.tryLock

```saqut signature
Result<bool> tryLock()
```

Takes the lock of the file if nobody else holds it. The lock keeps out only those who also ask for it.

**Returns**: `false` when someone else holds it.

**Errors**: The file is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.lock

```saqut signature
Result<void> lock()
```

Like [`File.tryLock`](/fs/#filetrylock), but waits until the lock is free.

**Errors**: The file is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.unlock

```saqut signature
Result<void> unlock()
```

Releases the lock.

**Errors**: The file is closed, or the system refuses.

**Error type**: `Closed` for a closed file; otherwise the system's reason.

#### File.close

```saqut signature
void close()
```

Closes the file and releases its lock. Closing again does nothing.

### openRead

```saqut signature
Result<File> openRead(path : string)
```

Opens an existing file for reading.

**Parameters**

- **path** (`string`): the file

**Returns**: a [`File`](/fs/#file).

**Errors**: The system refuses.

**Error type**: The system's reason.

### openWrite

```saqut signature
Result<File> openWrite(path : string)
```

Opens a file for writing: creates it, or empties it.

**Parameters**

- **path** (`string`): the file

**Returns**: a [`File`](/fs/#file).

**Errors**: The system refuses.

**Error type**: The system's reason.

### openAppend

```saqut signature
Result<File> openAppend(path : string)
```

Opens a file for writing at the end; creates it if needed. Every write goes to the end.

**Parameters**

- **path** (`string`): the file

**Returns**: a [`File`](/fs/#file).

**Errors**: The system refuses.

**Error type**: The system's reason.

### openUpdate

```saqut signature
Result<File> openUpdate(path : string)
```

Opens an existing file for reading and writing without emptying it.

**Parameters**

- **path** (`string`): the file

**Returns**: a [`File`](/fs/#file).

**Errors**: The file does not exist, or the system refuses.

**Error type**: The system's reason.

### list

```saqut signature
Result<string[]> list(path : string)
```

Lists the names (not paths) in a directory.

**Parameters**

- **path** (`string`): the directory

**Returns**: the names, sorted.

**Errors**: The system refuses.

**Error type**: The system's reason.

### walk

```saqut signature
Result<string[]> walk(path : string)
```

Lists everything below a directory, at any depth. Symbolic links are not entered.

**Parameters**

- **path** (`string`): the directory

**Returns**: the paths, each starting with `path`, sorted.

**Errors**: The path is not a directory, or the system refuses.

**Error type**: The system's reason.

### mkdir

```saqut signature
Result<void> mkdir(path : string)
```

Creates one directory. Its parent must exist.

**Parameters**

- **path** (`string`): the directory

**Errors**: The parent is missing, the name exists, or the system refuses.

**Error type**: The system's reason.

### mkdirAll

```saqut signature
Result<void> mkdirAll(path : string)
```

Creates a directory and every missing parent. One that exists is not an error.

**Parameters**

- **path** (`string`): the directory

**Errors**: A part of the path is a file, or the system refuses.

**Error type**: The system's reason.

### removeFile

```saqut signature
Result<void> removeFile(path : string)
```

Deletes a file or a symbolic link, not a directory.

**Parameters**

- **path** (`string`): the file

**Errors**: The path is a directory, or the system refuses.

**Error type**: The system's reason.

### removeAll

```saqut signature
Result<void> removeAll(path : string)
```

Removes a directory with everything in it; a single file is removed too. It does not ask. A symbolic link is removed, not what it points to.

**Parameters**

- **path** (`string`): the path

**Errors**: The path does not exist, or the system refuses.

**Error type**: The system's reason.

### rmdir

```saqut signature
Result<void> rmdir(path : string)
```

Removes an empty directory.

**Parameters**

- **path** (`string`): the directory

**Errors**: The directory is not empty, or the system refuses.

**Error type**: The system's reason.

### copyFile

```saqut signature
Result<void> copyFile(
    from_ : string,
    to : string
)
```

Copies a file and replaces an existing target.

**Parameters**

- **from_** (`string`): the file to copy
- **to** (`string`): the target

**Errors**: Both names are the same file, or the system refuses.

**Error type**: `InvalidArgument` when both names are the same file; otherwise the system's reason.

### renameFile

```saqut signature
Result<void> renameFile(
    from_ : string,
    to : string
)
```

Renames or moves a file and replaces an existing target.

**Parameters**

- **from_** (`string`): the old name
- **to** (`string`): the new name

**Errors**: The system refuses.

**Error type**: The system's reason.

### copyDirectory

```saqut signature
Result<void> copyDirectory(
    from_ : string,
    to : string
)
```

Copies a directory with everything in it. Links stay links, permissions are kept. On an error what was copied stays.

**Parameters**

- **from_** (`string`): the directory to copy
- **to** (`string`): the target; it must not exist, its parent must

**Errors**: The source is not a directory, the target exists or lies inside the source, or the system refuses.

**Error type**: `InvalidArgument` for a wrong source or a target inside it, `AlreadyExists` when the target exists; otherwise the system's reason.

### createFile

```saqut signature
Result<void> createFile(path : string)
```

Creates a new empty file.

**Parameters**

- **path** (`string`): the file

**Errors**: The name already exists, or the system refuses.

**Error type**: The system's reason.

### isEmpty

```saqut signature
Result<bool> isEmpty(path : string)
```

Is it a directory without entries, or a file of size 0?

**Parameters**

- **path** (`string`): the path

**Returns**: `true` or `false`.

**Errors**: The system refuses.

**Error type**: The system's reason.

### fileSize

```saqut signature
Result<long> fileSize(path : string)
```

Asks the size of a file.

**Parameters**

- **path** (`string`): the file

**Returns**: the size in bytes.

**Errors**: The path is a directory, or the system refuses.

**Error type**: The system's reason.

### modifiedTime

```saqut signature
Result<long> modifiedTime(path : string)
```

Asks when something last changed.

**Parameters**

- **path** (`string`): the path

**Returns**: milliseconds since 1970-01-01 UTC.

**Errors**: The system refuses.

**Error type**: The system's reason.

### FileInfo struct

```saqut signature
struct FileInfo {
    size : long;
    modified : long;
    mode : int;
    owner : int;
    group : int;
    kind : FileKind;
}
```

Details of a file or a directory.

**Fields**

- **size** (`long`): bytes
- **modified** (`long`): last change, in milliseconds since 1970 UTC
- **mode** (`int`): the permission bits, 0 to 4095 (octal 644 is 420)
- **owner** (`int`): the number of the owner
- **group** (`int`): the number of the group
- **kind** (`FileKind`): a [`FileKind`](/fs/#filekind)

### FileKind

```saqut signature
enum FileKind {
    File,
    Directory,
    Symlink,
    Other
}
```

What a path names, in a [`FileInfo`](/fs/#fileinfo-struct).

**Values**

- **File**: an ordinary file
- **Directory**: a directory
- **Symlink**: a symbolic link; only [`linkInfo`](/fs/#linkinfo) reports it
- **Other**: something else, such as a device

### fileInfo

```saqut signature
Result<FileInfo> fileInfo(path : string)
```

Asks the details. A symbolic link is followed.

**Parameters**

- **path** (`string`): the path

**Returns**: a [`FileInfo`](/fs/#fileinfo-struct).

**Errors**: The system refuses.

**Error type**: The system's reason.

### linkInfo

```saqut signature
Result<FileInfo> linkInfo(path : string)
```

Like [`fileInfo`](/fs/#fileinfo), about the link itself.

**Parameters**

- **path** (`string`): the path

**Returns**: a [`FileInfo`](/fs/#fileinfo-struct).

**Errors**: The system refuses.

**Error type**: The system's reason.

### setPermissions

```saqut signature
Result<void> setPermissions(
    path : string,
    mode : int
)
```

Changes the permission bits. A symbolic link is followed.

**Parameters**

- **path** (`string`): the path
- **mode** (`int`): 0 to 4095; octal 755 is 493

**Errors**: The number is out of range, or the system refuses.

**Error type**: The system's reason.

### isExecutable

```saqut signature
bool isExecutable(path : string)
```

May this program run the file?

**Parameters**

- **path** (`string`): the file

**Returns**: `true` or `false`.

### setModifiedTime

```saqut signature
Result<void> setModifiedTime(
    path : string,
    milliseconds : long
)
```

Sets the time of the last change.

**Parameters**

- **path** (`string`): the path
- **milliseconds** (`long`): since 1970 UTC

**Errors**: The system refuses.

**Error type**: The system's reason.

### symlink

```saqut signature
Result<void> symlink(
    target : string,
    path : string
)
```

Makes a symbolic link: a file that points to another path.

**Parameters**

- **target** (`string`): where it points, taken as written
- **path** (`string`): the new link

**Errors**: The system refuses, for example because the name exists.

**Error type**: The system's reason.

### hardLink

```saqut signature
Result<void> hardLink(
    target : string,
    path : string
)
```

Gives a file a second name.

**Parameters**

- **target** (`string`): the existing file
- **path** (`string`): the second name

**Errors**: The system refuses.

**Error type**: The system's reason.

### readLink

```saqut signature
Result<string> readLink(path : string)
```

Reads where a symbolic link points.

**Parameters**

- **path** (`string`): the link

**Returns**: the target as written in the link.

**Errors**: The path is not a link, or the system refuses.

**Error type**: The system's reason.

### realPath

```saqut signature
Result<string> realPath(path : string)
```

Gives the full path without links, `.` and `..`.

**Parameters**

- **path** (`string`): an existing path

**Returns**: the path.

**Errors**: The path does not exist, or the system refuses.

**Error type**: The system's reason.

### createTempFile

```saqut signature
Result<string> createTempFile(
    prefix : string
)
```

Creates a new empty file, private to you, in the temporary directory. You remove it.

**Parameters**

- **prefix** (`string`): the start of the name, without `/`

**Returns**: the path.

**Errors**: The prefix holds `/`, or the system refuses.

**Error type**: `InvalidArgument` for a prefix with `/`; otherwise the system's reason.

### createTempDirectory

```saqut signature
Result<string> createTempDirectory(
    prefix : string
)
```

Like [`createTempFile`](/fs/#createtempfile), for a directory. [`removeAll`](/fs/#removeall) removes it.

**Parameters**

- **prefix** (`string`): the start of the name, without `/`

**Returns**: the path.

**Errors**: The prefix holds `/`, or the system refuses.

**Error type**: `InvalidArgument` for a prefix with `/`; otherwise the system's reason.

### writeFileAtomic

```saqut signature
Result<void> writeFileAtomic(
    path : string,
    data : byte[]
)
```

Replaces the content so that a reader never sees half a file. Permissions of an existing file are kept.

**Parameters**

- **path** (`string`): the file
- **data** (`byte[]`): the new content

**Errors**: The system refuses.

**Error type**: The system's reason.

### DiskSpace struct

```saqut signature
struct DiskSpace {
    total : long;
    available : long;
}
```

The space of a file system, in bytes.

**Fields**

- **total** (`long`): its size
- **available** (`long`): what you may still use

### diskSpace

```saqut signature
Result<DiskSpace> diskSpace(path : string)
```

Asks the space of the file system that holds a path.

**Parameters**

- **path** (`string`): the path

**Returns**: a [`DiskSpace`](/fs/#diskspace-struct).

**Errors**: The system refuses.

**Error type**: The system's reason.

### FileChangeKind

```saqut signature
enum FileChangeKind {
    Created,
    Changed,
    Removed,
    Renamed,
    Overflow
}
```

The kind of a [`FileChange`](/fs/#filechange).

**Values**

- **Created**: something new, also moved in
- **Changed**: content or attributes; may come more than once
- **Removed**: removed or moved out
- **Renamed**: renamed inside the directory
- **Overflow**: changes were lost; look at the directory again

### FileChange

```saqut signature
struct FileChange {
    path : string;
    oldPath : opt<string>;
    kind : FileChangeKind;
}
```

One change, from [`watch`](/fs/#watch).

**Fields**

- **path** (`string`): the path, beginning with the watched path
- **oldPath** (`opt<string>`): the name before a `Renamed`, else `null`
- **kind** (`FileChangeKind`): a [`FileChangeKind`](/fs/#filechangekind)

### watch

```saqut signature
Result<channel<FileChange>> watch(
    path : string
)
```

Reports the changes of a directory (or one file) as they happen. Subdirectories are not watched inside. Close the channel to stop; it also ends when the path is removed.

**Parameters**

- **path** (`string`): what to watch

**Returns**: a `channel<FileChange>`, see [`FileChange`](/fs/#filechange).

**Errors**: The system refuses, for example because the path does not exist.

**Error type**: The system's reason.

### glob

```saqut signature
Result<string[]> glob(pattern : string)
```

Finds the paths that match a pattern: `*` any letters of one name, `?` one letter, `[a-z]` and `[!a-z]` one of a set, `**` any number of directories. Names that start with `.` need a pattern that does.

**Parameters**

- **pattern** (`string`): the pattern; ending in `/` gives only directories

**Returns**: the paths, sorted; an empty array when nothing matches.

**Errors**: A `[` without `]`.

**Error type**: `InvalidArgument`.

## Reading

In the reference: [`readFile`](/fs/#readfile).

`readFile` reads a whole file, or a part of it; use the second form for a very large file. To read a file a little at a time, see [open files](#open-files) below. It gives bytes; [`utf8` or `latin1`](/encoding/) turn them into text.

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

In the reference: [`writeFile`](/fs/#writefile), [`appendFile`](/fs/#appendfile), [`createFile`](/fs/#createfile), [`copyFile`](/fs/#copyfile), [`renameFile`](/fs/#renamefile), [`removeFile`](/fs/#removefile).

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

In the reference: [`existsFile`](/fs/#existsfile), [`isFile`](/fs/#isfile), [`isDirectory`](/fs/#isdirectory), [`isEmpty`](/fs/#isempty), [`fileSize`](/fs/#filesize), [`modifiedTime`](/fs/#modifiedtime).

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

In the reference: [`list`](/fs/#list), [`walk`](/fs/#walk), [`mkdir`](/fs/#mkdir), [`rmdir`](/fs/#rmdir), [`removeAll`](/fs/#removeall).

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

In the reference: [`File`](/fs/#file), [`openRead`](/fs/#openread), [`openWrite`](/fs/#openwrite), [`openAppend`](/fs/#openappend), [`openUpdate`](/fs/#openupdate).

Members of `File`: [`File.read`](/fs/#fileread), [`File.readLine`](/fs/#filereadline), [`File.write`](/fs/#filewrite), [`File.seek`](/fs/#fileseek), [`File.position`](/fs/#fileposition), [`File.truncate`](/fs/#filetruncate), [`File.sync`](/fs/#filesync), [`File.close`](/fs/#fileclose).

Close what you open: a thread that ends normally leaves its files open. Write [`defer file.close();`](/errors/#cleaning-up-defer) right after opening, and the file is closed however the block ends (new in 2.0.1). If a thread dies of a panic, the files it owns are closed ([what stops when](/what-stops-when/)).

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

In the reference: [`File.tryLock`](/fs/#filetrylock), [`File.lock`](/fs/#filelock), [`File.unlock`](/fs/#fileunlock).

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

In the reference: [`fileInfo`](/fs/#fileinfo), [`linkInfo`](/fs/#linkinfo), [`FileInfo`](/fs/#fileinfo-struct), [`FileKind`](/fs/#filekind), [`setPermissions`](/fs/#setpermissions), [`isExecutable`](/fs/#isexecutable), [`setModifiedTime`](/fs/#setmodifiedtime), [`symlink`](/fs/#symlink), [`hardLink`](/fs/#hardlink), [`readLink`](/fs/#readlink), [`realPath`](/fs/#realpath).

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

In the reference: [`mkdirAll`](/fs/#mkdirall), [`createTempFile`](/fs/#createtempfile), [`createTempDirectory`](/fs/#createtempdirectory), [`writeFileAtomic`](/fs/#writefileatomic), [`diskSpace`](/fs/#diskspace), [`copyDirectory`](/fs/#copydirectory), [`glob`](/fs/#glob).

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

In the reference: [`watch`](/fs/#watch), [`FileChange`](/fs/#filechange), [`FileChangeKind`](/fs/#filechangekind).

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
