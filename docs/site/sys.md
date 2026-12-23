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
