---
title: "buffer"
description: "Build and read binary data: numbers and text as bytes."
tableOfContents:
  maxHeadingLevel: 4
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

## Reference

Every name needs an import from `"buffer"`; methods need none.

**Error types**: an entry names the `type` of its [error](/errors/).

### newBuffer

```saqut signature
Buffer newBuffer()
Buffer newBuffer(bigEndian : bool)
```

Gives an empty buffer.

**Parameters**

- **bigEndian** (`bool`): `true` writes numbers big endian; the default is little endian

### Buffer

```saqut signature
struct Buffer {
    data : byte[];
    bigEndian : bool;
}
```

Bytes being written. Make one with [`newBuffer`](/buffer/#newbuffer).

**Fields**

- **data** (`byte[]`): the bytes written so far
- **bigEndian** (`bool`): byte order of numbers; you may change it between two writes

#### Buffer.writeByte

```saqut signature
void writeByte(value : byte)
```

Writes one byte.

**Parameters**

- **value** (`byte`): the byte

#### Buffer.writeShort

```saqut signature
void writeShort(value : int)
```

Writes two bytes: the low 16 bits of the value (70000 reads back as 4464).

**Parameters**

- **value** (`int`): a number from 0 to 65535

#### Buffer.writeInt

```saqut signature
void writeInt(value : int)
```

Writes four bytes. Write a `uint` as `value as int`.

**Parameters**

- **value** (`int`): the number

#### Buffer.writeLong

```saqut signature
void writeLong(value : long)
```

Writes eight bytes. Write a `ulong` as `value as long`.

**Parameters**

- **value** (`long`): the number

#### Buffer.writeDouble

```saqut signature
void writeDouble(value : double)
```

Writes a `double` as eight bytes.

**Parameters**

- **value** (`double`): the number

#### Buffer.writeBytes

```saqut signature
void writeBytes(data : byte[])
```

Writes the bytes as they are, without a length.

**Parameters**

- **data** (`byte[]`): the bytes

#### Buffer.writeString

```saqut signature
void writeString(text : string)
```

Writes the length of the UTF-8 form (four bytes) and then the bytes.

**Parameters**

- **text** (`string`): the text

#### Buffer.toBytes

```saqut signature
byte[] toBytes()
```

Gives a copy of everything written.

### newBufferReader

```saqut signature
BufferReader newBufferReader(data : byte[])
BufferReader newBufferReader(
    data : byte[],
    bigEndian : bool
)
```

Gives a reader that starts at the first byte. The data is not copied.

**Parameters**

- **data** (`byte[]`): bytes to read
- **bigEndian** (`bool`): `true` reads numbers big endian; the default is little endian

### BufferReader

```saqut signature
struct BufferReader {
    data : byte[];
    at : int;
    bigEndian : bool;
}
```

Bytes being read. Make one with [`newBufferReader`](/buffer/#newbufferreader).

**Fields**

- **data** (`byte[]`): the bytes to read
- **at** (`int`): position of the next byte
- **bigEndian** (`bool`): byte order of numbers; you may change it between two reads

#### BufferReader.remaining

```saqut signature
int remaining()
```

Gives the number of bytes not read yet.

#### BufferReader.readByte

```saqut signature
Result<byte> readByte()
```

Reads one byte.

**Errors**: Not enough bytes left. The position does not move.

**Error type**: `InvalidData`.

#### BufferReader.readShort

```saqut signature
Result<int> readShort()
```

Reads two bytes as a number from 0 to 65535.

**Errors**: Not enough bytes left. The position does not move.

**Error type**: `InvalidData`.

#### BufferReader.readInt

```saqut signature
Result<int> readInt()
```

Reads four bytes. For a `uint` use `value as uint`.

**Errors**: Not enough bytes left. The position does not move.

**Error type**: `InvalidData`.

#### BufferReader.readLong

```saqut signature
Result<long> readLong()
```

Reads eight bytes. For a `ulong` use `value as ulong`.

**Errors**: Not enough bytes left. The position does not move.

**Error type**: `InvalidData`.

#### BufferReader.readDouble

```saqut signature
Result<double> readDouble()
```

Reads a `double` from eight bytes.

**Errors**: Not enough bytes left. The position does not move.

**Error type**: `InvalidData`.

#### BufferReader.readBytes

```saqut signature
Result<byte[]> readBytes(count : int)
```

Gives the next `count` bytes as a new array.

**Parameters**

- **count** (`int`): how many bytes

**Errors**: `count` is negative, or not enough bytes are left. The position does not move.

**Error type**: `InvalidArgument` for a negative `count`, `InvalidData` when bytes are missing.

#### BufferReader.readString

```saqut signature
Result<string> readString()
```

Reads what [`Buffer.writeString`](/buffer/#bufferwritestring) wrote.

**Errors**: The length does not fit what is left, or the bytes are not UTF-8 text. The position does not move.

**Error type**: `InvalidData`.

## Writing and reading every type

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
