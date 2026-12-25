---
title: "terminal"
description: "Ask about the terminal, read key presses and get the window size."
---

A **terminal** is the text window you type commands in. The `terminal` module asks about it.

- `bool isTTY()`<br />true when standard output is a terminal, not a file or a pipe
- `bool isErrorTTY()`<br />the same for standard error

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

```saqut title="errtty.sqt"
import { isTTY, isErrorTTY } from "terminal";

int main() {
    print(isTTY().toString());
    print(isErrorTTY().toString());
    return 0;
}
```

```text output
false
false
```

## Reading key presses: raw mode

Normally the terminal gives your program a whole line after Enter, and shows what you type. In **raw mode** each key press arrives at once and nothing is shown.

- `Result<void> setRaw(on : bool)`<br />turns raw mode on or off; an error when standard input is not a terminal

Read the keys with `read` from [`stdin`](/standard-streams/). In raw mode:

- Enter is the byte 13.
- Ctrl+C is the byte 3 and does not end the program, so watch for it yourself. Ctrl+Z, Ctrl+\, Ctrl+S and Ctrl+Q are bytes too.
- Some keys are several bytes; the up arrow is 27, 91, 65.

However the program ends, the terminal gets its old setting back (only `kill -9` cannot be followed).

This program prints the bytes of each key until you press `q` or Ctrl+C. Run it in a terminal:

```saqut title="keys.sqt"
import { setRaw } from "terminal";
import { read } from "stdin";

Result<void> work() {
    setRaw(true)?;
    print("press keys, q ends");
    while (true) {
        let pressed : byte[] = read(32)?;
        if (pressed.length == 0 || pressed[0] == 113 || pressed[0] == 3) {
            break;
        }
        print(pressed.toString());
    }
    setRaw(false)?;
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
setRaw: standard input is not a terminal
```

That is the output when the input is not a terminal. In a terminal, after pressing `a`, the up arrow and `q`, it showed:

```text
press keys, q ends
[97]
[27, 91, 65]
```

The repository's `examples/keys.sqt` is a longer program of this kind.

## The size of the window

- `struct Size { columns : int; rows : int; }`
- `Result<Size> size()`<br />the width and height in character cells; an error when the program has no terminal

```saqut title="notty.sqt"
import { setRaw, size, Size } from "terminal";

int main() {
    setRaw(true) catch e {
        print(e.message);
    };
    let window : Size = size() catch e {
        print(e.message);
        return 0;
    };
    print(window.columns);
    return 0;
}
```

```text output
setRaw: standard input is not a terminal
size: standard output, input and error are not terminals
```

This was run without a terminal. In a terminal, `window.columns` and `window.rows` hold its size.
