---
title: "stdin, stdout and stderr"
description: "Read the program's input and write to its output and error streams."
---

A program receives text on its **standard input** and writes to **standard output**. Error messages go to **standard error**, so they can be separated from the results.

## stdin

- `Result<opt<string>> readLine()`<br />the next line, without the line break; null when the input has ended
- `Result<string> readAll()`<br />all of the input as text
- `Result<byte[]> readBytes()`<br />input as bytes

```saqut title="lines.sqt"
import { readLine } from "stdin";

Result<int> count() {
    let total = 0;
    while (true) {
        const line : string = readLine()? else { break; };
        total += 1;
        print(total.toString() + ": " + line);
    }
    return total;
}

int main() {
    print(count() ?? -1);
    return 0;
}
```

```text input
apple
pear
```

```text output
1: apple
2: pear
2
```

The block marked "input" is what the program receives. To try it, pipe text into the program:

```bash
printf 'apple\npear\n' | saqut run lines.sqt
```

You can also type the lines yourself and end the input with Ctrl+D.

`readAll` does **not** check that the input is UTF-8 text, so invalid bytes end up inside the string. When that matters, read with `readBytes` and convert with `decode` from [`utf8`](/encoding/).

## stdout and stderr

Both modules have the same two functions:

- `Result<void> write(text : string)`
- `Result<void> writeBytes(data : byte[])`

Unlike `print`, `write` is called with exactly the text you give; put `\n` yourself where a line has to end.

```saqut title="write.sqt"
import { write } from "stdout";
import { write as writeError } from "stderr";

Result<void> report() {
    write("result: ")?;
    write("42\n")?;
    writeError("warning: example\n")?;
    return;
}

int main() {
    report() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
result: 42
```

```text stderr
warning: example
```

All of these fail when the stream cannot be read or written.
