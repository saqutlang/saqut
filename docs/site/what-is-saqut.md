---
title: What is saQut
description: What saQut 2 is, what it gives you, and which parts work today.
---

saQut is a statically typed, compiled language for **Linux x86-64**. Source files
end in `.sqt`. The compiler turns them into machine code through LLVM.

```saqut title="hello.sqt"
int main() {
    print("Hello, saQut");
    return 0;
}
```

```text output
Hello, saQut
```

## What the language has

- **Types:** structs, classes with single inheritance, interfaces, enums and generics.
- **Explicit conversions:** a value does not change its numeric type on its own; you write `as`.
- **Empty values:** only `opt<T>` can be empty.
- **Errors:** expected failures are `Result<T>` values. A mistake such as an index out of range stops the program with a panic, which cannot be caught.
- **Memory:** reference counting frees objects, and a cycle collector frees objects that only reference each other. You do not write `free`.
- **Concurrency:** green threads started with `spawn`, channels, `mutex` and `atomic`. There is no `async` or `await`.

## Status

saQut 2.0 is out. "Stable" means implemented and covered by tests. "Beta" parts work
and are tested too, but their details may still change.

| Feature | Status |
|---|---|
| Structs, classes, interfaces, enums, generics, lambdas, modules | Stable |
| `opt<T>`, `Result<T>`, bounds and arithmetic checks | Stable |
| Reference counting with cycle collection, `weak<T>` | Stable |
| `static` members, `defer` (new in 2.0.1) | Stable |
| Standard library: strings, arrays, `decimal`, math | Stable |
| Green threads, channels, `mutex`, `atomic` | Beta |
| VS Code extension, language server (`saqut lsp`), debugger (`saqut dap`) | Beta |
| Standalone executables (`saqut build`) | Beta |
| Debug information for gdb and lldb | Experimental |
| Files, paths, standard input and output, encodings, system information, time, other programs and signals | Beta |
| `Map`, `Set`, JSON, CSV, XML, regular expressions, TCP and HTTP | Beta |
| HTTPS client and server (new in 2.0.1) | Beta |
| SQLite, zlib and OpenSSL modules | Beta |
| `saqut fmt`, `saqut lint`, `saqut lab` (new in 2.0.1) | Beta |
| [Calling C libraries](/c-libraries/) from saQut | Beta |
| Single-file installation | Planned |

What the next release brings is on the [roadmap](/roadmap/).

## License

saQut 2 is released under the
[MIT license](https://github.com/saqutlang/saqut/blob/v2/LICENSE).
