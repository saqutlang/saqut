---
title: "zlib"
description: "Compression of bytes and .gz files."
---

The `zlib` module makes bytes smaller and reads and writes `.gz` files. The machine that runs the program needs the library zlib (`libz.so.1`).

```saqut title="pack.sqt"
import { compress, decompress } from "zlib";

int main() {
    let data : byte[] = byte.create(1000, 7);
    let small : byte[] = compress(data);
    let back : byte[] = decompress(small, 1000) catch e {
        print(e.message);
        return 1;
    };
    print((small.length < 100).toString() + " " + (back.length as string));
    return 0;
}
```

```text output
true 1000
```

## Bytes

- `byte[] compress(data : byte[])`<br />the zlib format, at the usual level
- `byte[] compress(data : byte[], level : int)`<br />0 (none) to 9 (smallest)
- `Result<byte[]> decompress(data : byte[], maxSize : int)`<br />never gives more than `maxSize` bytes

## Files

- `Result<GzWriter> openGzWriter(path : string)`, or with a `level`
- `Result<GzReader> openGzReader(path : string)`

A `GzWriter` has `write(data)` and `close()`. A `GzReader` has `read(count)`, `readAll(maxSize)` and `close()`. Close a writer yourself: the end of `main` does not write what is still waiting.
