---
title: "zlib"
description: "Compression of bytes and .gz files."
tableOfContents:
  maxHeadingLevel: 4
---

**Compression** writes the same data with fewer bytes, so it takes less space and travels faster. The `zlib` module compresses byte arrays and reads and writes `.gz` files, the kind the `gzip` program makes.

## Reference

Every name needs an import from `"zlib"`; methods need none.

### compress

```saqut signature
byte[] compress(data : byte[])
byte[] compress(data : byte[], level : int)
```

Compresses bytes into the zlib format. A level outside -1 to 9 is moved to the nearest end.

**Parameters**

- **data** (`byte[]`): the bytes
- **level** (`int`): 0 (no compression) to 9 (smallest); -1 is the usual level

**Returns**: the compressed bytes. It fails only when memory runs out, with a panic.

### decompress

```saqut signature
Result<byte[]> decompress(
    data : byte[],
    maxSize : int
)
```

Unpacks what `compress` made. It never gives more than `maxSize` bytes, so that a small file cannot fill the memory.

**Parameters**

- **data** (`byte[]`): the compressed bytes
- **maxSize** (`int`): the largest result you accept

**Returns**: the original bytes.

**Errors**: The data is damaged, cut or followed by other bytes, the result is larger than `maxSize`, or `maxSize` is negative.

**Error type**: `InvalidData` for bad data, `LimitReached` for a result that is too large, `InvalidArgument` for a negative `maxSize`.

### openGzWriter

```saqut signature
Result<GzWriter> openGzWriter(path : string)
Result<GzWriter> openGzWriter(
    path : string,
    level : int
)
```

Creates a `.gz` file, or replaces the one that is there.

**Parameters**

- **path** (`string`): the file
- **level** (`int`): 0 (no compression) to 9 (smallest); -1 is the usual level

**Returns**: a [`GzWriter`](/zlib/#gzwriter).

**Errors**: The folder is missing, the file cannot be written, the path holds a zero byte, or `level` is outside -1 to 9.

**Error type**: `NotFound` for a missing folder, `InvalidArgument` for a bad path or level, otherwise `Other`.

### openGzReader

```saqut signature
Result<GzReader> openGzReader(path : string)
```

Opens a `.gz` file for reading.

**Parameters**

- **path** (`string`): the file

**Returns**: a [`GzReader`](/zlib/#gzreader).

**Errors**: The file is missing or cannot be read, or the path holds a zero byte.

**Error type**: `NotFound` for a missing file, `InvalidArgument` for a zero byte, otherwise `Other`.

### GzWriter

```saqut signature
class GzWriter {}
```

A `.gz` file open for writing.

#### GzWriter.write

```saqut signature
Result<void> write(data : byte[])
```

Writes the next bytes.

**Parameters**

- **data** (`byte[]`): the bytes

**Errors**: The file is closed, or writing fails.

**Error type**: `Closed` or `Other`.

#### GzWriter.close

```saqut signature
Result<void> close()
```

Writes what is still waiting and closes the file. A second call does nothing. **Always call it**: the end of `main` does not write the rest.

**Errors**: The rest cannot be written.

**Error type**: `Other`.

### GzReader

```saqut signature
class GzReader {}
```

A `.gz` file open for reading.

#### GzReader.read

```saqut signature
Result<byte[]> read(count : int)
```

Reads at most `count` unpacked bytes.

**Parameters**

- **count** (`int`): the most bytes to give

**Returns**: the bytes; an empty array at the end.

**Errors**: The file is closed, damaged, cut or not a gzip file, or cannot be read. If only the last few bytes of the file (its checksum) are missing, older versions of zlib do not report it; the data you get is whole.

**Error type**: `Closed`, `InvalidArgument` for a negative `count`, `InvalidData` for a bad file, otherwise `Other`.

#### GzReader.readAll

```saqut signature
Result<byte[]> readAll(maxSize : int)
```

Reads the rest of the file.

**Parameters**

- **maxSize** (`int`): the largest result you accept

**Returns**: the bytes.

**Errors**: As for `read`, or the result would be larger than `maxSize`.

**Error type**: As for `read`, and `LimitReached` when it is too large.

#### GzReader.close

```saqut signature
void close()
```

Closes the file. A second call does nothing.

## First example

```saqut title="pack.sqt"
import { compress, decompress } from "zlib";

int main() {
    let data : byte[] = byte.create(1000, 7);
    let small : byte[] = compress(data);
    let back : byte[] = decompress(small, 1000) catch e {
        print(e.message);
        return 1;
    };
    print(small.length < 100);
    print(back.length);
    decompress(small, 10) catch e {
        print(e.type);
    };
    return 0;
}
```

```text output
true
1000
LimitReached
```

The compressed data does not say how large the original is, so you set the limit.

## A `.gz` file

```saqut title="gzfile.sqt"
import { openGzWriter, openGzReader, GzWriter, GzReader } from "zlib";

Result<void> work() {
    let writer : GzWriter = openGzWriter("note.gz")?;
    writer.write("hello, hello, hello" as byte[])?;
    writer.close()?;

    let reader : GzReader = openGzReader("note.gz")?;
    print(reader.readAll(1000)? as string);
    reader.close();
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
hello, hello, hello
```

## If the library is missing

The module looks for `libz.so.1` when your program starts, and only in programs that import it. The places are, in order:

1. the library places of the system,
2. the folder of your program and its `lib/` folder,
3. the copy that comes inside the saQut package (`saqut run` only).

If none of them has it, the program does not start, and the message names the library and every place that was tried.

`saqut build` does not look into the package. It prints what the program needs, and that library must be installed on the computer that runs the program, or put next to the program or into `lib/` beside it.
