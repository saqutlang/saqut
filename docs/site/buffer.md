---
title: "buffer"
description: "Read and write numbers and text at fixed places in a byte array."
tableOfContents:
  maxHeadingLevel: 4
---

*New in 2.0.1.* This page describes `buffer` as it is in saQut 2.0.1. The module in 2.0.0 is different; see [Moving from 2.0.0](#moving-from-200).

A file format or a network message is often a sequence of bytes with numbers at fixed places. A `Buffer` reads and writes such numbers in a `byte[]` of yours.

```saqut title="first.sqt"
import { createBuffer, Buffer } from "buffer";

int main() {
    let data : byte[] = byte.create(8);
    let out : Buffer = createBuffer(data);
    out.writeInt(0, 7, true);
    out.writeInt(4, 7, false);
    print(data.toString());
    print(out.readInt(4, false));
    return 0;
}
```

```text output
[7, 0, 0, 0, 0, 0, 0, 7]
7
```

`createBuffer` does not copy: the buffer and `data` are the same bytes. It does not grow either. Make the array as large as you need with `byte.create(n)`, or add to it with `push`; the buffer sees the new bytes.

Every operation says **where**: the first argument is the offset, counted from 0. Numbers of more than one byte also say their **byte order**. With `true` the lowest byte comes first (**little endian**); with `false` the highest byte comes first (**big endian**, common in network formats). There is no default.

## Outside the buffer

An operation that does not fit in the array is a panic, like an index outside an array. The message shows your line, and no byte is written. A negative offset is outside too.

Data from a file or a network may be too short. Check its length first:

```saqut title="check.sqt"
import { createBuffer, Buffer } from "buffer";

int main() {
    let input : Buffer = createBuffer([1, 0]);
    if (input.bytes.length < 4) {
        print("too short");
        return 0;
    }
    print(input.readInt(0, true));
    return 0;
}
```

```text output
too short
```

## Reference

`createBuffer`, `concat` and `Buffer` need an import from `"buffer"`; methods need none.

### createBuffer

```saqut signature
Buffer createBuffer(bytes : byte[])
```

Gives a buffer over `bytes`. The array is not copied.

**Parameters**

- **bytes** (`byte[]`): the bytes to read and write

### concat

```saqut signature
Buffer concat(parts : Buffer[])
```

Gives one new buffer with the bytes of all parts, in order.

**Parameters**

- **parts** (`Buffer[]`): the buffers to join

### Buffer

```saqut signature
struct Buffer {
    bytes : byte[];
}
```

A view of a byte array. It can be sent to a thread like any struct.

**Fields**

- **bytes** (`byte[]`): the array under the buffer

#### Buffer.writeByte

```saqut signature
void writeByte(offset : int, value : byte)
```

Writes one byte.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`byte`): the number to write

#### Buffer.writeShort

```saqut signature
void writeShort(
    offset : int,
    value : int,
    littleEndian : bool
)
```

Writes two bytes: the low 16 bits of the value. `-1` and `65535` write the same bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`int`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeInt

```saqut signature
void writeInt(
    offset : int,
    value : int,
    littleEndian : bool
)
```

Writes four bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`int`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeUint

```saqut signature
void writeUint(
    offset : int,
    value : uint,
    littleEndian : bool
)
```

Writes four bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`uint`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeLong

```saqut signature
void writeLong(
    offset : int,
    value : long,
    littleEndian : bool
)
```

Writes eight bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`long`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeUlong

```saqut signature
void writeUlong(
    offset : int,
    value : ulong,
    littleEndian : bool
)
```

Writes eight bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`ulong`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeFloat

```saqut signature
void writeFloat(
    offset : int,
    value : double,
    littleEndian : bool
)
```

Writes the value as a four byte IEEE 754 number. Digits that do not fit are lost; a value too large becomes infinity.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`double`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeDouble

```saqut signature
void writeDouble(
    offset : int,
    value : double,
    littleEndian : bool
)
```

Writes a `double` as eight bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **value** (`double`): the number to write
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.writeString

```saqut signature
int writeString(offset : int, text : string)
```

Writes the UTF-8 bytes of the text and gives their number. The length is not written; write it yourself if the reader needs it.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **text** (`string`): the text

#### Buffer.set

```saqut signature
void set(offset : int, data : byte[])
```

Writes all of `data` at `offset`. `data` may be the buffer's own array.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **data** (`byte[]`): the bytes to write

#### Buffer.copy

```saqut signature
void copy(target : Buffer, offset : int)
```

Writes all of this buffer into `target` at `offset`. The two may share their bytes.

**Parameters**

- **target** (`Buffer`): the buffer to write into
- **offset** (`int`): the place, counted from 0

#### Buffer.clone

```saqut signature
Buffer clone()
```

Gives a buffer with its own copy of the bytes.

#### Buffer.readByte

```saqut signature
byte readByte(offset : int)
```

Reads one byte.

**Parameters**

- **offset** (`int`): the place, counted from 0

#### Buffer.readShort

```saqut signature
int readShort(
    offset : int,
    littleEndian : bool
)
```

Reads two bytes as a number from -32768 to 32767.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readUshort

```saqut signature
int readUshort(
    offset : int,
    littleEndian : bool
)
```

Reads two bytes as a number from 0 to 65535.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readInt

```saqut signature
int readInt(
    offset : int,
    littleEndian : bool
)
```

Reads four bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readUint

```saqut signature
uint readUint(
    offset : int,
    littleEndian : bool
)
```

Reads four bytes as a number without a sign.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readLong

```saqut signature
long readLong(
    offset : int,
    littleEndian : bool
)
```

Reads eight bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readUlong

```saqut signature
ulong readUlong(
    offset : int,
    littleEndian : bool
)
```

Reads eight bytes as a number without a sign.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readFloat

```saqut signature
double readFloat(
    offset : int,
    littleEndian : bool
)
```

Reads a four byte IEEE 754 number.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readDouble

```saqut signature
double readDouble(
    offset : int,
    littleEndian : bool
)
```

Reads a `double` from eight bytes.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **littleEndian** (`bool`): `true` for little endian, `false` for big endian

#### Buffer.readString

```saqut signature
Result<string> readString(
    offset : int,
    length : int
)
```

Reads `length` bytes as text.

**Parameters**

- **offset** (`int`): the place, counted from 0
- **length** (`int`): how many bytes to read

**Errors**: The bytes are not UTF-8 text. A range outside the buffer is a panic, not an error.

**Error type**: `InvalidData`.

## A message with parts

The lengths are known only after you have the parts, so build the parts first and join them.

```saqut title="message.sqt"
import { createBuffer, concat, Buffer } from "buffer";

int main() {
    let body : byte[] = byte.create(32);
    let used : int = createBuffer(body).writeString(0, "hello");

    let head : Buffer = createBuffer(byte.create(4));
    head.writeInt(0, used, false);

    let message : Buffer = concat([head, createBuffer(body.slice(0, used))]);
    print(message.bytes.toString());

    let size : int = message.readInt(0, false);
    let text : string = message.readString(4, size) catch e {
        print(e.message);
        return 1;
    };
    print(text);
    return 0;
}
```

```text output
[0, 0, 0, 5, 104, 101, 108, 108, 111]
hello
```

## Exercise

Write three numbers of two bytes each into an array and read them back with a loop.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { createBuffer, Buffer } from "buffer";

int main() {
    let numbers : int[] = [10, 20, 30];
    let b : Buffer = createBuffer(byte.create(numbers.length * 2));
    for (let i : int = 0; i < numbers.length; i += 1) {
        b.writeShort(i * 2, numbers[i], true);
    }
    for (let at : int = 0; at < b.bytes.length; at += 2) {
        print(b.readShort(at, true));
    }
    return 0;
}
```

```text output
10
20
30
```

</details>

## Moving from 2.0.0

*New in 2.0.1.*

In 2.0.0 a `Buffer` grew as you wrote into it, and a separate `BufferReader` read the bytes. In 2.0.1 one `Buffer` does both over an array that you make, and every operation takes an offset.

| In 2.0.0 | In 2.0.1 |
|---|---|
| `newBuffer()` | `createBuffer(byte.create(n))`, with `n` large enough |
| `newBuffer(true)` for big endian | pass `false` as `littleEndian` in each operation |
| `newBufferReader(data)` | `createBuffer(data)` |
| the type `BufferReader` | the type `Buffer` |
| `out.toBytes()` | `out.bytes` (the same array), or `out.clone().bytes` for a copy |
| `input.remaining()` | keep your own `offset`: `input.bytes.length - offset` |
| `out.writeBytes(data)` | `out.set(offset, data)` |
| `input.readBytes(count)` | `input.bytes.slice(offset, offset + count)` |

Two things behave differently. Reading past the end is now a panic, not an `Error`, so check the length first. `writeString` no longer writes the length before the text: write it yourself.
