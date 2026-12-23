---
title: "terminal"
description: "Ask whether the program runs in a terminal."
---

The `terminal` module has one function.

- `bool isTTY()`<br />true when standard output is a terminal, not a file or a pipe

It helps a program decide whether to print decorations that make no sense in a file.

```saqut title="use.sqt"
import { isTTY } from "terminal";

int main() {
    if (isTTY()) {
        print("running in a terminal");
    } else {
        print("output is redirected");
    }
    return 0;
}
```

```text output
output is redirected
```

This is the output when it goes into a file or another program, as in `saqut run use.sqt > out.txt`. Run directly in a terminal, the program prints `running in a terminal`.
