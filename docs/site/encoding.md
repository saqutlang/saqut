---
title: "utf8 and latin1"
description: "Turn text into bytes and bytes into text."
---

Files and streams carry bytes. An **encoding** says which bytes stand for which letters. Both modules have the same two functions:

- `byte[] encode(text : string)`<br />text to bytes
- `Result<string> decode(data : byte[])`<br />bytes to text; an error if the bytes are not valid

Nothing is converted behind your back: you choose the encoding and call it.

```saqut title="use.sqt"
import { encode, decode } from "utf8";
import { encode as toLatin1, decode as fromLatin1 } from "latin1";

int main() {
    let bytes : byte[] = encode("kuş");
    print(bytes.length);
    print(decode(bytes) ?? "invalid");

    let other : byte[] = toLatin1("abc");
    print(fromLatin1(other) ?? "invalid");
    return 0;
}
```

```text output
4
kuş
abc
```

The conversions `text as byte[]` and `bytes as string` exist today. `bytes as string` checks nothing; `utf8` `decode` reports invalid input.

## When the bytes are wrong

`decode` of `utf8` says where the problem starts (counting bytes from 0). Latin-1 has only 256 letters: its `encode` stops the program with a panic for a letter it does not have.

```saqut title="bad.sqt"
import { decode } from "utf8";

int main() {
    let text : string = decode([104 as byte, 255 as byte]) catch e {
        print(e.message);
        yield "";
    };
    return 0;
}
```

```text output
invalid UTF-8 at byte 1
```

```saqut title="panic.sqt"
import { encode } from "latin1";

int main() {
    let data : byte[] = encode("kuş");
    return 0;
}
```

```text panic
panic: character does not fit in Latin-1
```
