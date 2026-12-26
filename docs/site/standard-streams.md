---
title: "stdin, stdout and stderr"
description: "Read the program's input and write to its output and error streams."
tableOfContents:
  maxHeadingLevel: 4
---

A program receives text on its **standard input** and writes to **standard output**. Error messages go to **standard error**, so they can be separated from the results.

## Reference

Import the names from `"stdin"`, `"stdout"` or `"stderr"`. [`write`](/standard-streams/#write) and [`writeBytes`](/standard-streams/#writebytes) exist in both output modules. To use both, rename one: `import { write as writeError } from "stderr";`.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### readLine

```saqut signature
Result<opt<string>> readLine()
```

Gives the next line of the input without its `\n`, or `null` when the input has ended. A `\r` before the `\n` stays.

**Errors**: The input cannot be read.

**Error type**: The system's reason.

### readAll

```saqut signature
Result<string> readAll()
```

Gives all that is left of the input as text. It does not check that the input is UTF-8.

**Errors**: The input cannot be read.

**Error type**: The system's reason.

### readBytes

```saqut signature
Result<byte[]> readBytes()
```

Gives all that is left of the input as bytes.

**Errors**: The input cannot be read.

**Error type**: The system's reason.

### read

```saqut signature
Result<byte[]> read(max : int)
```

Gives at least one and at most `max` bytes, as soon as there are any. An empty array means the input has ended.

**Parameters**

- **max** (`int`): the most bytes to take

**Errors**: `max` is below 1, or the input cannot be read.

**Error type**: `InvalidArgument` when `max` is below 1; otherwise the system's reason.

### write

```saqut signature
Result<void> write(text : string)
Result<void> write(text : string)
```

Writes exactly this text, to standard output (`"stdout"`) or standard error (`"stderr"`). No line break is added.

**Parameters**

- **text** (`string`): what to write

**Errors**: The stream cannot be written, for example a closed pipe or a full disk.

**Error type**: The system's reason.

### writeBytes

```saqut signature
Result<void> writeBytes(data : byte[])
Result<void> writeBytes(data : byte[])
```

Like [`write`](/standard-streams/#write), with bytes.

**Parameters**

- **data** (`byte[]`): what to write

**Errors**: The stream cannot be written, for example a closed pipe or a full disk.

**Error type**: The system's reason.

## stdin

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
