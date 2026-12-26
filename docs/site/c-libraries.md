---
title: "Using C Libraries"
description: "Call libraries installed on your system from saQut with an extern block."
---

A **library** is a collection of ready-made functions. Many of the libraries on a computer are written in the C language: compression, databases, mathematics. With an `extern` block your saQut program can call them.

## When do you need it?

Look in the [standard library](/string-members/) first. Use a C library when what you need is not there, and a library for it already exists on the system, for example an image library.

[SQLite](/sqlite/), [OpenSSL](/openssl/) and [zlib](/zlib/) already have ready modules in the standard library, so you do not need to bind them yourself. This page uses some of them only to teach.

The price is safety. saQut checks your own code, but it cannot check the C code. Read [what can stop your program](#what-stops-the-program-and-what-does-not) before you use this in real work. You do not need to know C well, but you need the function's **declaration**: the line in the library's documentation or header file that names its parameters and their types.

## The smallest example

`libm` is the mathematics library of Linux, so every system has it. It has a function `hypot` that gives the long side of a right triangle.

```saqut title="first.sqt"
extern "libm.so.6" {
    double hypot(x : double, y : double);
}

int main() {
    print(hypot(3.0, 4.0));
    return 0;
}
```

```text output
5
```

The `extern` block names the library file and lists the functions you want. Each line is a **signature**: the result type, the name and the parameters, with no body. After that you call the function like any other.

`saqut build` tells you what the finished program needs on the computer that runs it:

```bash
saqut build first.sqt -o first
```

```text
needs at run time: libm.so.6
```

A block may give more than one name, `extern "libz.so.1", "libz.so"`. The first one that works is used.

## Numbers and text

C has number types of its own. Inside an `extern` block you can use names for them such as `size_t` and `c_long`; outside the block the values are ordinary `int`, `long`, `ulong` and `double`. Numbers are never converted by themselves: write `value as long` or `value as ulong`.

A saQut `string` can be given where C expects text. Text that C returns is copied into a new `string`.

```saqut title="text.sqt"
extern "libc.so.6" {
    size_t strlen(text : string);
    c_long labs(value : c_long);
    opt<string> getenv(name : string);
}

int main() {
    print(strlen("hello") as int);
    print(labs(-42 as long));
    print(getenv("SAQUT_NO_SUCH_VARIABLE") ?? "not set");
    return 0;
}
```

```text output
5
42
not set
```

`getenv` returns nothing when the variable does not exist, so its result is `opt<string>`.

## Types

| In C | Write in saQut |
|---|---|
| `const char *` | `string` |
| `int`, `unsigned` | `int`, `uint` |
| `long` | `c_long` |
| `unsigned long` | `c_ulong` |
| `long long` | `long` |
| `size_t` | `size_t` |
| `signed char` | `i8` |
| `unsigned char` | `byte` |
| `short` | `i16` |
| `unsigned short` | `u16` |
| `float` | `f32` |
| `double` | `double` |
| `bool` | `bool` |
| pointer to numbers | an array |
| pointer to a hidden object | `handle` |
| `struct` | `struct` |

A pointer is the address of something in memory. A number that does not fit the C type, and text with a zero byte inside, stop the thread with a panic.

## Arrays

An array of numbers (`byte[]`, `int[]`, `uint[]`, `long[]`, `ulong[]`, `double[]`) is given to C as the address of its contents. C is not told the length, so most functions take it as a second parameter.

```saqut title="array.sqt"
import { encode } from "utf8";

extern "libz.so.1", "libz.so" {
    c_ulong crc32(crc : c_ulong, data : byte[], length : uint);
}

int main() {
    let data : byte[] = encode("hello");
    print(crc32(0 as ulong, data, data.length as uint).toString());
    return 0;
}
```

```text output
907060870
```

When C writes into an array, make it large enough first with `byte.create(n)`, and afterwards cut it to the written length with `slice`. A function that writes past the end of an array damages the program's memory.

## `out`: a result through a parameter

C functions often give a second result by writing into a variable of yours. Mark that parameter with `out`, both in the signature and in the call.

```saqut title="out.sqt"
extern "libm.so.6" {
    double frexp(value : double, out exponent : int);
}

int main() {
    let exponent : int = 0;
    let mantissa : double = frexp(48.0, out exponent);
    print(mantissa);
    print(exponent);
    return 0;
}
```

```text output
0.75
6
```

The variable must be a local variable with exactly the parameter's type, and it needs a value before the call. `out` works for numbers, `bool`, handles and the structs described below.

## Handles and closing them

Many libraries give you an object whose inside you never see: an open file, a database. Declare it as a `handle`. Next to it you can write its **closer**, the code that releases it.

```saqut title="handle.sqt"
import { encode, decode } from "utf8";

extern "libz.so.1", "libz.so" {
    handle GzFile close(file) { gzclose(file); }

    opt<GzFile> gzopen(path : string, mode : string);
    int gzwrite(file : GzFile, data : byte[], length : uint);
    int gzread(file : GzFile, data : byte[], length : uint);
    int gzclose(closes file : GzFile);
}

Result<void> work() {
    let data : byte[] = encode("written through zlib");

    let writing : GzFile = gzopen("note.gz", "wb") else {
        return Error("cannot open note.gz for writing");
    };
    gzwrite(writing, data, data.length as uint);
    writing.close();

    let reading : GzFile = gzopen("note.gz", "rb") else {
        return Error("cannot open note.gz for reading");
    };
    let buffer : byte[] = byte.create(100);
    let count : int = gzread(reading, buffer, buffer.length as uint);
    reading.close();

    print(decode(buffer.slice(0, count))?);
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
written through zlib
```

- `x.close()` runs the closer. A second `close()` does nothing.
- Mark a C function that closes the handle itself with `closes`, as `gzclose` is here.
- Any other use of a closed handle stops the thread with a panic:

```saqut title="closed.sqt"
extern "libz.so.1", "libz.so" {
    handle GzFile close(file) { gzclose(file); }

    opt<GzFile> gzopen(path : string, mode : string);
    int gzputs(file : GzFile, text : string);
    int gzclose(closes file : GzFile);
}

int main() {
    let file : GzFile = gzopen("a.gz", "wb") else {
        return 1;
    };
    file.close();
    file.close(); // a second close does nothing
    print("closed");
    gzputs(file, "too late");
    return 0;
}
```

```text panic
the handle was already closed
```

A handle without a closer (`handle Name;`) has no `close()`; only a `closes` function ends it.

When a thread stops with a panic, saQut runs the closers of the handles it owns. It does **not** run them when a thread ends normally, when `main` ends or panics, or when you call `exit`. Close what you open, above all when data still has to reach the disk.

## `opt` and `NULL`

C uses `NULL` for "nothing", for example when a file cannot be opened. Write `opt<...>` where that can happen, and take the value out with `else`:

```saqut title="null.sqt"
extern "libz.so.1", "libz.so" {
    handle GzFile close(file) { gzclose(file); }

    opt<GzFile> gzopen(path : string, mode : string);
    int gzclose(closes file : GzFile);
}

int main() {
    let file : GzFile = gzopen("missing/folder.gz", "rb") else {
        print("not opened");
        return 0;
    };
    file.close();
    return 0;
}
```

```text output
not opened
```

If a function returns `NULL` and the signature has no `opt`, the thread panics. A parameter of type `opt<...>` can be given `null`, and C receives `NULL`. An empty array is not `NULL`.

## `frees`: text you have to give back

Some functions return text that you must release afterwards. Name the releasing function with `frees`; saQut copies the text and then calls it.

```saqut title="frees.sqt"
extern "libc.so.6" {
    string strdup(text : string) frees free;
}

int main() {
    print(strdup("a copy made by C"));
    return 0;
}
```

```text output
a copy made by C
```

## Copying bytes from a pointer

A `string` result is enough for most text. It is not when the data can hold a zero byte, because a `string` result ends at the first one, or when the length comes from another function. Then take the pointer as a `long` and copy the bytes into an array with `memcpy`:

```saqut title="bytes.sqt"
extern "libc.so.6" {
    long strerror(number : int);
    size_t strlen(text : long);
    long memcpy(target : byte[], source : long, length : size_t);
}

int main() {
    let pointer : long = strerror(2);
    let data : byte[] = byte.create(strlen(pointer) as int);
    memcpy(data, pointer, data.length as ulong);
    print(data.length);
    print(data as string);
    return 0;
}
```

```text output
25
No such file or directory
```

Ask for the length first and make the array that large: saQut cannot check `memcpy`, and writing past the end damages memory. Copy right away, before another call to the library can make the pointer invalid.

## `borrowed`: a handle that is not yours

A function may return a handle that belongs to someone else. Write `borrowed` before it: its closer never runs, and `close()` on it is a panic. saQut keeps nothing for it, so receiving many of them does not use more memory.

If the same address was also given to you as your own, the borrowed value refers to your handle, and `close()` on it closes that handle. Moving the borrowed value does not move the ownership.

```saqut title="borrowed.sqt"
extern "libsqlite3.so.0" {
    handle Db close(db) { sqlite3_close(db); }
    handle Statement close(statement) { sqlite3_finalize(statement); }

    int sqlite3_open(path : string, out db : opt<Db>);
    int sqlite3_prepare_v2(db : Db, sql : string, length : int,
                           out statement : opt<Statement>, tail : opt<long[]>);
    borrowed Db sqlite3_db_handle(statement : Statement);
    int sqlite3_step(statement : Statement);
    int sqlite3_column_int(statement : Statement, column : int);
    string sqlite3_errmsg(db : Db);
    int sqlite3_close(closes db : Db);
    int sqlite3_finalize(closes statement : Statement);
}

Result<void> work() {
    let opened : opt<Db> = null;
    sqlite3_open(":memory:", out opened);
    let db : Db = opened else {
        return Error("no memory for the database");
    };

    let prepared : opt<Statement> = null;
    sqlite3_prepare_v2(db, "select 6 * 7", -1, out prepared, null);
    let statement : Statement = prepared else {
        return Error(sqlite3_errmsg(db));
    };

    // the database belongs to whoever opened it: this value must not close it
    let owner : Db = sqlite3_db_handle(statement);
    print(sqlite3_errmsg(owner));

    sqlite3_step(statement);
    print(sqlite3_column_int(statement, 0));
    statement.close();
    db.close();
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
not an error
42
```

The example uses `opt<long[]>` with `null` for a pointer it does not need.

## C structs

A `struct` inside the block has the memory layout that C uses. Write the fields in the same order as in the C header. C always gets a copy, never your own object.

```saqut title="struct.sqt"
extern "libc.so.6" {
    struct Tm {
        second : int;
        minute : int;
        hour : int;
        day : int;
        month : int;
        year : int;
        weekday : int;
        yearday : int;
        dst : int;
        offset : c_long;
        zone : string;
    }
    opt<Tm> gmtime(time : long[]);
}

int main() {
    let when : long[] = [86400];
    let parts : Tm = gmtime(when) else {
        return 1;
    };
    print(1900 + parts.year);
    print(parts.day);
    print(parts.zone);
    return 0;
}
```

```text output
1970
2
GMT
```

The function above returns the address of C's own struct, and saQut copies it. How a struct crosses the border:

- `f(r : Name)`: C gets a copy; what it writes is thrown away.
- `f(out r : Name)`: after the call, `r` holds a new struct with what C wrote.
- `Name f()` or `opt<Name> f()`: a copy of the struct C points to.
- `Name f() frees g`: the same, then `g` releases C's memory.

A `string` field is allowed only in a struct that comes from C, as `zone` here.

For a large struct, or a C **union** (fields that share the same memory), write the size in bytes and the place of every field you need:

```saqut title="union.sqt"
extern "libc.so.6" {
    struct Number(8) {
        value : double at 0;
        bits : ulong at 0;
    }
    long memcpy(out target : Number, source : double[], length : size_t);
}

int main() {
    let number : Number = {value = 0.0, bits = 0 as ulong};
    let source : double[] = [1.0];
    memcpy(out number, source, 8 as ulong);
    print(number.value);
    print(number.bits.toString());
    return 0;
}
```

```text output
1
4607182418800017408
```

`memcpy` copies bytes. Here it writes the number `1.0` into the struct, and the two fields read the same eight bytes in two ways. When C receives such a struct, the fields are written in the order you declared them, so a later field overwrites an earlier one that shares its place. Take sizes and places from the header (`sizeof`, `offsetof`); a wrong number is not caught.

## Errors from the library

C has no common way to report an error. One function returns `false`, another `NULL`, another a number. Check each result and turn a failure into a [`Result`](/errors/):

```saqut title="errors.sqt"
extern "libsqlite3.so.0" {
    handle Db close(db) { sqlite3_close(db); }

    int sqlite3_open(path : string, out db : opt<Db>);
    int sqlite3_exec(db : Db, sql : string, callback : opt<long[]>, argument : opt<long[]>,
                     message : opt<long[]>);
    int sqlite3_extended_errcode(db : Db);
    string sqlite3_errmsg(db : Db);
    int sqlite3_close(closes db : Db);
}

Result<void> run(db : Db, sql : string) {
    if (sqlite3_exec(db, sql, null, null, null) != 0) {
        // ask right away, before anything else is called
        let code : int = sqlite3_extended_errcode(db);
        let message : string = sqlite3_errmsg(db);
        return Error(message, ErrorType.InvalidArgument, code as string);
    }
    return;
}

int main() {
    let opened : opt<Db> = null;
    sqlite3_open(":memory:", out opened);
    let db : Db = opened else {
        return 1;
    };
    run(db, "selec 1") catch e {
        print(e.message);
        print(e.code);
    };
    db.close();
    return 0;
}
```

```text output
near "selec": syntax error
1
```

Read the library's error message **right after** the failing call, with no loop and no call to a saQut function in between. Libraries keep the last error for each operating system thread, and a saQut thread can move to another one at those points. The C variable `errno` cannot be read yet; use the library's own error functions where it has them.

## A library that may be missing

Without `optional`, a program whose library or function is missing does not start, and the message lists every place that was tried. If the program can work without the library, write `extern optional` with a name, and load it yourself:

```saqut title="optional.sqt"
extern optional "libnot-installed.so.1" as extra {
    int extra_version();
}

int main() {
    extra.load() catch e {
        print("running without the extra library");
        print(e.type.toString());
        return 0;
    };
    print(extra_version());
    return 0;
}
```

```text output
running without the extra library
NotFound
```

Nothing is loaded before `main`. `load()` returns a `Result`, and calling a function of the block before a successful `load()` is a panic. Functions that only newer versions of a library have can go into a second `optional` block.

## Where the library is searched

1. The library places of the system.
2. The folder of the program and its `lib/` folder. With `saqut run` this is the folder of the source file; for a built program it is the folder of the executable.
3. The `lib` folder of the compiler (`saqut run` only).

The current directory is not searched as such. A name that starts with `/` is a full path and is used as it is; another name containing `/` is a compile error. A library is accepted only if it has **all** the functions of the block. `saqut check` and the editor do not open libraries.

## Threads

- A C call keeps the operating system thread it runs on until it returns. When one call lasts more than 10 milliseconds, saQut starts another operating system thread so that other saQut threads continue. Only the caller waits.
- When `main` ends normally, saQut waits for the C calls that are still running. After a panic in `main` or `exit`, the process ends at once.
- In a program with an `extern` block, `main` stays on the process's first operating system thread, which some libraries require.
- A handle belongs to the thread that received it. Give it to another one with `move`; with `copy` the other thread can use it, but the owner stays. A handle travels inside a `struct`:

```saqut title="thread.sqt"
extern "libz.so.1", "libz.so" {
    handle GzFile close(file) { gzclose(file); }

    opt<GzFile> gzopen(path : string, mode : string);
    int gzputs(file : GzFile, text : string);
    int gzclose(closes file : GzFile);
}

struct Job {
    file : GzFile;
}

void writer(job : Job, done : channel<bool>) {
    gzputs(job.file, "written by another thread\n");
    job.file.close();
    done.send(true);
}

int main() {
    let file : GzFile = gzopen("job.gz", "wb") else {
        return 1;
    };
    let job : Job = {file = file};
    let done : channel<bool> = channel<bool>(1);
    spawn writer(move job, done);
    done.receive();
    print("done");
    return 0;
}
```

```text output
done
```

A class cannot be sent to another thread. A class that wraps a handle hands over the handle, and the receiver wraps it again.

## Offering it to the rest of your program

An `extern` block and its handles exist only in the file where they are written; they cannot be exported. Give other files ordinary functions or classes. This file has the block:

```saqut title="gz.sqt" module
extern "libz.so.1", "libz.so" {
    handle GzFile close(file) { gzclose(file); }

    opt<GzFile> gzopen(path : string, mode : string);
    int gzputs(file : GzFile, text : string);
    int gzclose(closes file : GzFile);
}

export class GzWriter {
    private file : GzFile;

    GzWriter(file : GzFile) {
        this.file = file;
    }

    public void line(text : string) {
        gzputs(this.file, text + "\n");
    }

    public Result<void> close() {
        if (gzclose(this.file) != 0) {
            return Error("could not finish the file", ErrorType.Other);
        }
        return;
    }
}

export Result<GzWriter> createGz(path : string) {
    let file : GzFile = gzopen(path, "wb") else {
        return Error("cannot create " + path);
    };
    return new GzWriter(file);
}
```

The file that uses it sees only `createGz` and `GzWriter`:

```saqut title="wrap.sqt"
import { createGz, GzWriter } from "gz.sqt";

Result<void> work() {
    let out : GzWriter = createGz("log.gz")?;
    out.line("first line");
    out.close()?;
    print("saved");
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
saved
```

An `export struct` may have a field of a handle type, so that the handle can be carried around; code in other files cannot use what is inside.

## What stops the program, and what does not

**You get an error value, and the program goes on:**

- The C function reports failure in its result, and you turn it into an `Error`.
- `load()` of an `optional` block fails.

**The thread stops with a panic** (in `main`, this ends the program):

- Using a closed handle, or closing a `borrowed` one.
- `NULL` where the signature has no `opt`.
- A number that does not fit the C type, or text with a zero byte.
- Calling into an `optional` block that is not loaded.

**The program does not start:**

- A library or a function of a block without `optional` is missing.

**The whole program crashes, and nothing can catch it.** saQut's guarantees end here:

- A mistake inside the C code: an invalid address, `abort()`, releasing memory twice.
- C writing past the end of an array or struct you gave it.
- A **wrong signature**: a missing parameter or a wrong type. The compiler **cannot** check a signature against the library. The result can be a crash or a silently wrong value.
- C code with recursion so deep that it uses up its stack.

The library runs in the same memory as your program. If you do not trust it, put the calls into a small program of their own and run that with [`exec`](/process/#exec): if it crashes, only it ends.

## Words you can use in a block

- `int f(x : int);`: a function of the library.
- `handle Name;`: a hidden object.
- `handle Name close(x) { ... }`: a hidden object with its closer.
- `closes x : Name`: this call closes the handle.
- `borrowed Name f();`: the returned handle belongs to someone else.
- `out x : T`: C writes the result into `x`.
- `opt<T>`: the value may be `NULL`.
- `string f() frees g;`: release the returned text with `g`.
- `struct Name { ... }`: a struct with C's layout.
- `struct Name(size) { field : T at offset; }`: a struct with places written by hand.
- `f32 i8 i16 u16 c_long c_ulong size_t`: C's number types.

A function can have at most 32 parameters.

## Not possible yet

C calling a saQut function (callbacks), functions with a variable number of arguments, arrays of fixed size inside a struct, arrays of structs, structs passed by value, and structs or buffers that the library keeps after the call. A function of a block cannot be used as a value or started directly with `spawn`.
