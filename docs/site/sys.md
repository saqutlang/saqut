---
title: "sys"
description: "Environment variables and program arguments."
---

The `sys` module gives a program what it was started with.

- `opt<string> env(name : string)`<br />an environment variable, or null if it is not set
- `string[] args()`<br />the arguments of the program; the program name is not among them

An **environment variable** is a named text the operating system passes to programs. Arguments are written after `--`.

```saqut title="use.sqt"
import { env, args } from "sys";

int main() {
    print(env("SAQUT_EXAMPLE") ?? "not set");
    print(args().length);
    for (const argument : string in args()) {
        print(argument);
    }
    return 0;
}
```

```text output
not set
0
```

Run it with arguments after `--` to see them:

```bash
saqut run use.sqt -- apple "two words"
```

```text
not set
2
apple
two words
```

## Changing variables and finding the program

- `struct EnvEntry { name : string; value : string; }`
- `EnvEntry[] allEnv()`<br />every environment variable, in no particular order
- `Result<void> setEnv(name : string, value : string)`<br />sets one for this program and for programs it starts afterwards
- `Result<void> removeEnv(name : string)`<br />removes it; a missing one is not an error
- `Result<string> executablePath()`<br />the file that is running; with `saqut run` that is saqut itself

Libraries of the system inside your program, for example the time zone, keep seeing the values the program was started with.

```saqut title="more.sqt"
import { env, allEnv, setEnv, removeEnv, executablePath, EnvEntry } from "sys";

Result<void> work() {
    setEnv("GREETING", "hello")?;
    print(env("GREETING") ?? "not set");
    let found : bool = false;
    for (const entry : EnvEntry in allEnv()) {
        if (entry.name == "GREETING") {
            found = entry.value == "hello";
        }
    }
    print(found.toString());
    removeEnv("GREETING")?;
    print(env("GREETING") ?? "not set");
    print((executablePath()? != "").toString());
    setEnv("A=B", "x")?;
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
hello
true
not set
true
setEnv "A=B": a variable name must not be empty or contain `=`
```
