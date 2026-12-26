<img src="docs/logo/logo.svg" alt="saQut logo" width="128">

# saQut

**A fast, statically typed systems language for Linux, with automatic memory management and green threads.**

saQut compiles through LLVM and aims for the speed of C without manual memory management. There is no garbage collector pausing your program, no `async`/`await`, and no way for two threads to write to the same object by accident.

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

> **Status: beta.** The language core works and is tested heavily, but details may still change. Parts marked *beta* in the table below are less settled than the core.

## Highlights

- **Native speed.** Programs are compiled to machine code by LLVM and start with a single command.
- **Automatic memory.** Reference counting frees objects as soon as they are unused. Reference cycles are found and freed too, without annotations.
- **Green threads.** `spawn` a function and talk to it over channels. Threads spread over all CPU cores, and a busy thread cannot starve the others.
- **Safe sharing.** Data crosses threads by `move`, `copy` or `share`. Shared writable data lives in a `mutex` and is reachable only inside `lock`.
- **No null surprises.** Only `opt<T>` can be empty, and expected errors travel as `Result<T>`.
- **You only pay for what you use.** A program without threads runs on one OS thread and uses no atomic reference counts.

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
curl -LO https://github.com/saqutlang/saqut/releases/download/v2.0.0-beta.3/saqut-2.0.0-beta.3-linux-x86_64.tar.gz
tar -xzf saqut-2.0.0-beta.3-linux-x86_64.tar.gz
mkdir -p ~/.local/bin
ln -sfn "$PWD/saqut-2.0.0-beta.3-linux-x86_64/bin/saqut" ~/.local/bin/saqut
```

Run a program, or make an executable of it:

```sh
saqut run hello.sqt
saqut build hello.sqt -o hello
```

`saqut help` lists the commands and `saqut docs` shows the documentation in the terminal.

### VS Code

The extension is in the archive and on the releases page:

```sh
code --install-extension saqut-lang-*.vsix
```

Then open a folder in VS Code, trust it, and open any `.sqt` file:

- Errors, completion, hover and "Go to Definition" work while you type.
- The ▷ button at the top right runs the file.
- **F5** debugs it: click left of a line number to set a breakpoint, then step with F10 and F11.

The extension looks for `saqut` in your `PATH`. If it is somewhere else, set `saqut.path` in your VS Code settings to its full path.

### Building from source

Only needed to work on the compiler itself. You need CMake 3.16+, Ninja, Python 3 and a C++20 compiler; LLVM is compiled too, which takes long and needs a lot of disk space.

```sh
git clone -b v2 https://github.com/saqutlang/saqut.git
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
| Standard library: strings, arrays, math | Stable |
| Standard library: files, paths, processes, terminal, time; `decimal` | Beta |
| Green threads, channels, `mutex`, `atomic`, `share` | Beta |
| VS Code extension: language server and debugger | Beta |
| Standalone executables (`saqut build`) | Beta |
| Debug information (DWARF) for gdb and lldb | Experimental |
| Networking: TCP, HTTP server and client | Beta |
| Calling your own C libraries | Planned |

"Stable" means implemented and covered by tests, not that the syntax is frozen.

## Performance

Median run time against the same program in C (`gcc -O2`), on an Intel Core i5-10200H:

| Benchmark | saQut | C | saQut / C |
|---|---:|---:|---:|
| `tree_build` | 783 ms | 847 ms | 0.92 |
| `binary_trees` | 996 ms | 975 ms | 1.02 |
| `tree_parse` | 1047 ms | 954 ms | 1.10 |
| `graph_cycles` | 534 ms | 173 ms | 3.1 |

`graph_cycles` is the weak spot: it builds reference cycles, which saQut has to find by itself while the C version frees them by hand.

Speedup of a CPU-bound program (`par_compute`) on the same machine, which has 4 physical and 8 logical cores: **3.8×** with 4 workers and **6.6×** with 8. Programs that fight over a single `mutex` do not scale that far yet.

The sources are in [`bench/`](bench) and the raw results in [`REPORT-T.md`](docs/reports/REPORT-T.md). The C comparison was measured during development, shortly before threads were added; single-threaded benchmarks have since stayed within about 4%.

## How it works

```
.sqt source → HeavyIR → LightIR → LLVM IR → machine code
```

HeavyIR shows every reference count and safety check as an explicit instruction, so nothing is hidden. Print it with `saqut program.sqt --dump-hir`.

Further reading (mostly in Turkish for now):

- [How saQut works, and why](https://github.com/saqutlang/saqut/issues/350): memory, threads, performance and the bugs we met
- [Architecture](docs/ARCHITECTURE.md)
- [Design decisions](docs/DECISIONS.md) and [their reasons](docs/ADR.md)
- [Roadmap](docs/PLAN.md)

## Testing

```sh
cmake --build build             # the tests as well
./build/saqut-tests all
./build/saqut-tests sqt
```

More than 440 saQut programs check output, errors and leaks. Programs that use threads run with both one and four workers. The suite also runs under AddressSanitizer, and mutation tests break the compiler on purpose to prove that the tests notice.

## Looking for saQut 1.x?

Version 1 is a different, simpler language. It lives on the [`1.0.1`](https://github.com/saqutlang/saqut/tree/1.0.1) branch, with builds under [Releases](https://github.com/saqutlang/saqut/releases) and its own license.

## Contributing

Bug reports with a small `.sqt` program that shows the problem are the most useful. For larger changes, please open an issue first.

## License

[MIT](LICENSE). Programs you write in saQut are yours.

The release package also contains third-party software, among it LLVM and lld (Apache License 2.0 with LLVM Exceptions). Their license texts are in the package's `licenses/` folder.
