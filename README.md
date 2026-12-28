<img src="docs/logo/logo.svg" alt="saQut logo" width="128">

# saQut

**A fast, statically typed systems language for Linux, with automatic memory management and green threads.**

saQut compiles through LLVM and aims for the speed of C without manual memory management. Memory is freed as soon as nothing uses it, there is no `async`/`await`, and no way for two threads to write to the same object by accident.

```c
void square(jobs : channel<int>, results : channel<int>) {
    for (const n : int in jobs) {
        results.send(n * n);
    }
}

int main() {
    let jobs : channel<int> = channel<int>(8);
    let results : channel<int> = channel<int>(8);
    for (let i : int = 0; i < 4; i += 1) {
        spawn square(jobs, results);
    }

    for (let n : int = 1; n <= 8; n += 1) {
        jobs.send(n);
    }
    jobs.close();

    let total : int = 0;
    for (let i : int = 0; i < 8; i += 1) {
        total += results.receive() ?? 0;
    }
    print(total); // 204
    return 0;
}
```

> **Status: 2.0, with a stable core.** The language core is tested heavily. Threads, most of the standard library and the tools are *beta*: they work and are tested, but their details may still change. [The table below](#feature-status) says which is which.

## Highlights

- **Native speed.** Programs are compiled to machine code by LLVM and start with a single command.
- **Automatic memory.** Reference counting frees objects as soon as they are unused. Reference cycles are found and freed too, without annotations: the cycle collector briefly pauses only the thread that owns that memory.
- **Green threads.** `spawn` a function and talk to it over channels. Threads spread over the CPU cores, and a thread that computes for a long time is interrupted so that waiting threads get a turn.
- **Safe sharing.** Data crosses threads by `move`, `copy` or `share`. Shared writable data lives in a `mutex` and is reachable only inside `lock`.
- **No null surprises.** Only `opt<T>` can be empty, and expected errors travel as `Result<T>`.
- **You only pay for what you use.** A program that never calls `spawn` starts no worker threads and uses no atomic reference counts.
- **Batteries included.** Files, processes, time, JSON, CSV, XML, regular expressions, TCP, HTTP and HTTPS (client and server), and bindings for SQLite, zlib and OpenSSL.
- **Tools in the same binary.** Formatter (`saqut fmt`), linter (`saqut lint`), laboratory (`saqut lab`), language server and debugger.

## New in 2.0.1

If you use 2.0.0, please update: 2.0.1 also fixes a bug that could leave a thread sleeping forever.

- HTTPS, both client and server.
- `defer` runs cleanup when a block ends, also after a panic.
- `static` functions and `static const` in classes.
- `saqut fmt` formats source files, `saqut lint` reports how the code looks.
- `saqut lab app.sqt` runs a program once and shows where its time and memory went.
- The `buffer` module was rewritten. This **breaks** 2.0.0 code that uses `newBuffer` or `newBufferReader`.

## A quick look

### Generics, structs and errors

```c
struct User {
    name : string;
    age : int;
}

T largest<T : Comparable>(items : T[]) {
    let best : T = items[0];
    for (const item : T in items) {
        if (item > best) {
            best = item;
        }
    }
    return best;
}

Result<int> parseAge(text : string) {
    let age : int = int.parse(text)?;
    if (age < 0) {
        return Error("age cannot be negative");
    }
    return age;
}

int main() {
    let users : User[] = [{name = "Ada", age = 36}, {name = "Linus", age = 21}];
    let ages : int[] = users.map(int(u : User) { return u.age; });
    print(largest(ages)); // 36

    let age : int = parseAge("-5") catch e {
        print(e.message); // age cannot be negative
        yield 0;
    };
    print(age); // 0
    return 0;
}
```

### Classes and interfaces

```c
interface Shape {
    double area();
}

class Circle implements Shape {
    private radius : double;

    public Circle(radius : double) {
        this.radius = radius;
    }

    public double area() {
        return 3.14159 * this.radius * this.radius;
    }
}
```

### Mistakes are caught early

Sending a value moves it to the other thread. Using it afterwards does not compile:

```
moved.sqt:9:11: error: `b` is used after it was moved by `send` [UseAfterMove]
  hint: write `copy` at the send to keep the value
```

## Getting started

saQut runs on **Linux x86-64** with glibc 2.35 or newer (Ubuntu 22.04, Debian 12 and later). Download the archive from the [releases page](https://github.com/saqutlang/saqut/releases), unpack it and it is ready; no compiler, linker or LLVM is needed.

```sh
mkdir -p ~/.local/share ~/.local/bin && cd ~/.local/share
curl -LO https://github.com/saqutlang/saqut/releases/download/v2.0.1/saqut-2.0.1-linux-x86_64.tar.gz
tar -xzf saqut-2.0.1-linux-x86_64.tar.gz
ln -sfn ~/.local/share/saqut-2.0.1-linux-x86_64/bin/saqut ~/.local/bin/saqut
saqut --version
```

If `saqut` is not found, `~/.local/bin` is not in your `PATH` yet; [Getting started](https://saqut.com/getting-started/) shows how to add it.

Run a program, or make an executable of it:

```sh
saqut run hello.sqt
saqut build hello.sqt -o hello
```

Check, format and lint it:

```sh
saqut check hello.sqt
saqut fmt hello.sqt
saqut lint hello.sqt
```

`saqut help` lists the commands and `saqut docs` shows the documentation in the terminal.

### VS Code

The extension is in the archive and on the releases page:

```sh
code --install-extension ~/.local/share/saqut-2.0.1-linux-x86_64/saqut-lang-*.vsix
```

Then open a folder in VS Code, trust it, and open any `.sqt` file:

- Errors, completion, hover and "Go to Definition" work while you type.
- The ▷ button at the top right runs the file.
- **F5** debugs it: click left of a line number to set a breakpoint, then step with F10 and F11.

The extension looks for `saqut` in your `PATH`. If it is somewhere else, set `saqut.path` in your VS Code settings to its full path.

### Building from source

Only needed to work on the compiler itself. You need CMake 3.16+, Ninja, Python 3 and a C++20 compiler; LLVM is compiled too, which takes long and needs a lot of disk space.

```sh
git clone -b 2.0.1 https://github.com/saqutlang/saqut.git
cd saqut
scripts/ci/build-llvm.sh        # once: builds LLVM into llvm-install-shared/
./build.sh                      # builds the Release compiler: build/saqut
```

See [docs/BUILD.md](docs/BUILD.md) for the LLVM packages it needs and for sanitizer builds.

## Feature status

| Feature | Status |
|---|---|
| Structs, classes, interfaces, enums, generics, lambdas, modules | Stable |
| `opt<T>`, `Result<T>`, bounds and arithmetic checks | Stable |
| Reference counting with cycle collection, `weak<T>` | Stable |
| `static` members, `defer` | Stable |
| Standard library: strings, arrays, `decimal`, math | Stable |
| Standard library: files, paths, processes, terminal, time, encodings | Beta |
| Standard library: `Map`, `Set`, JSON, CSV, XML, regular expressions | Beta |
| Green threads, channels, `mutex`, `atomic`, `share` | Beta |
| VS Code extension: language server and debugger | Beta |
| Standalone executables (`saqut build`) | Beta |
| Debug information (DWARF) for gdb and lldb | Experimental |
| Networking: TCP, HTTP and HTTPS server and client | Beta |
| Calling C libraries (`extern`); SQLite, zlib, OpenSSL | Beta |
| Formatter, linter, laboratory | Beta |

"Stable" means implemented and covered by tests, not that the syntax is frozen. "Beta" parts work and are tested too, but their details may still change.

## Performance

Ten small programs on one thread, measured with 2.0.0-rc.1 on an Intel Core i5-10200H. In the geometric mean saQut takes 1.13 times as long as C++ (Rust 0.99, Java 1.05, Go 1.34). It is level with C++ in function calls and clearly behind it in some others, such as `nbody`. Start-up and compilation, about 0.1 s, are not counted.

[All numbers, the method and the code](https://saqut.com/benchmarks/)

## How it works

```
.sqt source → HeavyIR → LightIR → LLVM IR → machine code
```

HeavyIR shows every reference count and safety check as an explicit instruction, so nothing is hidden. Print it with `saqut program.sqt --dump-hir`.

Documentation in English and Turkish: [saqut.com](https://saqut.com/). `saqut docs` shows the English pages in the terminal.

Design notes for people who work on the compiler are **in Turkish**:

- [How saQut works, and why](https://github.com/saqutlang/saqut/issues/350): memory, threads, performance and the bugs we met
- [Architecture](docs/ARCHITECTURE.md)
- [Design decisions](docs/DECISIONS.md) and [their reasons](docs/ADR.md)
- [Plans and open questions](docs/PLAN.md)

## Testing

```sh
cmake --build build                # the tests as well
ctest --test-dir build             # everything
./build/saqut-tests sqt            # only the saQut programs
```

More than 880 saQut programs check output, errors and leaks. Programs that use threads run with both one and four workers. On GitHub the suite also runs under AddressSanitizer and ThreadSanitizer, and mutation tests break the compiler on purpose to prove that the tests notice.

## Looking for saQut 1.x?

Version 1 is a different, simpler language. It lives on the [`1.0.1`](https://github.com/saqutlang/saqut/tree/1.0.1) branch, with builds under [Releases](https://github.com/saqutlang/saqut/releases) and its own license.

## Contributing

Bug reports with a small `.sqt` program that shows the problem are the most useful. For larger changes, please open an issue first.

## License

[MIT](LICENSE). Programs you write in saQut are yours.

The release package also contains third-party software, among it LLVM and lld (Apache License 2.0 with LLVM Exceptions). Their license texts are in the package's `licenses/` folder.
