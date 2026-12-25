---
title: "buffer"
description: "Build and read binary data: numbers and text as bytes."
---

A file format or a network message is often a sequence of bytes with numbers at fixed places. The `buffer` module writes such bytes and reads them back.

```saqut title="first.sqt"
import { newBuffer, newBufferReader, Buffer, BufferReader } from "buffer";

Result<void> work() {
    let out : Buffer = newBuffer();
    out.writeInt(7);
    out.writeString("hi");
    let data : byte[] = out.toBytes();
    print(data.toString());

    let input : BufferReader = newBufferReader(data);
    print(input.readInt()?);
    print(input.readString()?);
    print(input.remaining());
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
[7, 0, 0, 0, 2, 0, 0, 0, 104, 105]
7
hi
0
```

`writeInt` writes four bytes. `writeString` writes the length of the text (four bytes) and then its bytes, so `readString` knows where the text ends. Read in the same order you wrote.

The number 7 appears as `7, 0, 0, 0`: the lowest byte comes first. This order is called **little endian**. The other order, **big endian**, puts the highest byte first; many network formats use it.

## Writing

- `struct Buffer`
- `Buffer newBuffer()`<br />empty, little endian
- `Buffer newBuffer(bigEndian : bool)`<br />`true` writes big endian
- `writeByte(byte)`<br />one byte
- `writeShort(int)`<br />two bytes, the low 16 bits
- `writeInt(int)`, `writeLong(long)`<br />four and eight bytes; write a `uint` or `ulong` as `value as int` or `as long`
- `writeDouble(double)`<br />eight bytes
- `writeBytes(byte[])`<br />the bytes as they are, without a length
- `writeString(string)`<br />the length and the bytes
- `byte[] toBytes()`<br />a copy of everything written

## Reading

- `struct BufferReader`
- `BufferReader newBufferReader(data : byte[])`
- `BufferReader newBufferReader(data : byte[], bigEndian : bool)`
- `int remaining()`<br />bytes not read yet

Each of these returns a [`Result`](/errors/):

- `Result<byte> readByte()`
- `Result<int> readShort()`<br />0 to 65535
- `Result<int> readInt()`
- `Result<long> readLong()`
- `Result<double> readDouble()`
- `Result<byte[]> readBytes(count : int)`
- `Result<string> readString()`

```saqut title="all.sqt"
import { newBuffer, newBufferReader, Buffer, BufferReader } from "buffer";

Result<void> work() {
    let out : Buffer = newBuffer(true); // big endian
    out.writeByte(1);
    out.writeShort(258);
    out.writeLong(5000000000);
    out.writeDouble(2.5);
    out.writeBytes([9, 8]);
    let data : byte[] = out.toBytes();
    print(data.length);
    print(data.slice(0, 3).toString());

    let input : BufferReader = newBufferReader(data, true);
    print(input.readByte()?);
    print(input.readShort()?);
    print(input.readLong()?.toString());
    print(input.readDouble()?.toString());
    print(input.readBytes(2)?.toString());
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
21
[1, 1, 2]
1
258
5000000000
2.5
[9, 8]
```

## Not enough bytes

Reading past the end is an error, and the position does not move.

```saqut title="short.sqt"
import { newBufferReader, BufferReader } from "buffer";

int main() {
    let input : BufferReader = newBufferReader([1, 0]);
    let number : int = input.readInt() catch e {
        print(e.message);
        yield -1;
    };
    print(number);
    print(input.remaining());
    return 0;
}
```

```text output
readInt: 4 bytes wanted at byte 0, 2 left
-1
2
```

## Exercise

Write two names into a buffer and read them back with a loop.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { newBuffer, newBufferReader, Buffer, BufferReader } from "buffer";

Result<void> work() {
    let out : Buffer = newBuffer();
    for (const name : string in ["Ada", "Kim"]) {
        out.writeString(name);
    }
    let input : BufferReader = newBufferReader(out.toBytes());
    while (input.remaining() > 0) {
        print(input.readString()?);
    }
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
Ada
Kim
```

</details>
