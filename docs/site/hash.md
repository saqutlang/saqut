---
title: "hash"
description: "Checksums, digests and message authentication codes."
tableOfContents:
  maxHeadingLevel: 4
---

A **hash function** turns any amount of bytes into a short value of fixed size, called a hash or **digest**. The same bytes always give the same digest, and a small change gives a completely different one. The `hash` module has these functions.

## Reference

Every name needs an import from `"hash"`; methods need none.

### sha256

```saqut signature
byte[] sha256(data : byte[])
```

The 32 byte SHA-256 digest, the usual choice.

**Parameters**

- **data** (`byte[]`): the bytes to hash

### sha512

```saqut signature
byte[] sha512(data : byte[])
```

The 64 byte SHA-512 digest.

**Parameters**

- **data** (`byte[]`): the bytes to hash

### hmacSha256

```saqut signature
byte[] hmacSha256(
    key : byte[],
    data : byte[]
)
```

32 byte HMAC-SHA-256 of the data under the key.

**Parameters**

- **key** (`byte[]`): the secret key
- **data** (`byte[]`): the message

### hmacSha512

```saqut signature
byte[] hmacSha512(
    key : byte[],
    data : byte[]
)
```

64 byte HMAC-SHA-512 of the data under the key.

**Parameters**

- **key** (`byte[]`): the secret key
- **data** (`byte[]`): the message

### constantTimeEquals

```saqut signature
bool constantTimeEquals(
    a : byte[],
    b : byte[]
)
```

Says whether two byte arrays are equal; the time does not depend on where they differ. Different lengths give `false` at once.

**Parameters**

- **a** (`byte[]`): first
- **b** (`byte[]`): second

### newSha256

```saqut signature
Sha256 newSha256()
```

An empty SHA-256.

### Sha256 struct

```saqut signature
struct Sha256 {
    state : uint[];
    constants : uint[];
    words : uint[];
    block : byte[];
    filled : int;
    total : ulong;
}
```

A SHA-256 fed piece by piece, for data that does not fit into memory.

**Fields**

- **state** (`uint[]`): used by the module; do not change
- **constants** (`uint[]`): used by the module; do not change
- **words** (`uint[]`): used by the module; do not change
- **block** (`byte[]`): used by the module; do not change
- **filled** (`int`): used by the module; do not change
- **total** (`ulong`): used by the module; do not change

#### Sha256.update

```saqut signature
void update(data : byte[])
```

Adds the next bytes; you may change the array afterwards.

**Parameters**

- **data** (`byte[]`): the bytes to hash

#### Sha256.digest

```saqut signature
byte[] digest()
```

The 32 byte digest of everything added so far; you can add more afterwards.

### crc32

```saqut signature
uint crc32(data : byte[])
```

The CRC-32 of zlib, gzip and PNG: finds accidental damage, not tampering.

**Parameters**

- **data** (`byte[]`): the bytes to hash

### fnv1a

```saqut signature
ulong fnv1a(data : byte[])
```

A fast 64 bit hash for hash tables; not for security.

**Parameters**

- **data** (`byte[]`): the bytes to hash

### md5

```saqut signature
byte[] md5(data : byte[])
```

16 byte digest, for old formats only: collisions are easy to make.

**Parameters**

- **data** (`byte[]`): the bytes to hash

### sha1

```saqut signature
byte[] sha1(data : byte[])
```

20 byte digest, for old formats only: collisions are practical.

**Parameters**

- **data** (`byte[]`): the bytes to hash

## First example

```saqut title="first.sqt"
import { sha256 } from "hash";
import { hexEncode } from "encoding";

int main() {
    let data : byte[] = "hello" as byte[];
    print(hexEncode(sha256(data)));
    return 0;
}
```

```text output
2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824
```

`"hello" as byte[]` gives the bytes of the text. [`hexEncode`](/encoding/) writes the 32 bytes of the digest as letters and digits.

## Which one

`crc32`, `fnv1a`, `md5` and `sha1` do not protect against someone who wants to fool you.

**Do not store passwords** as a plain digest, not even SHA-256. These functions are made to be fast, so guessing passwords is fast too.

```saqut title="all.sqt"
import { crc32, fnv1a, md5, sha1, sha512 } from "hash";
import { hexEncode } from "encoding";

int main() {
    let data : byte[] = "hello" as byte[];
    print(crc32(data) as<hexadecimal> string);
    print(fnv1a(data) as<hexadecimal> string);
    print(hexEncode(md5(data)));
    print(hexEncode(sha1(data)));
    print(hexEncode(sha512(data)).length);
    return 0;
}
```

```text output
3610a686
a430d84680aabd0b
5d41402abc4b2a76b9719d911017c592
aaf4c61ddcc5e8a2dabede0f3b482cd9aea9434d
128
```

## Large data, piece by piece

```saqut title="pieces.sqt"
import { sha256, newSha256, Sha256 } from "hash";
import { hexEncode } from "encoding";

int main() {
    let hash : Sha256 = newSha256();
    hash.update("hel" as byte[]);
    hash.update("lo" as byte[]);
    print(hexEncode(hash.digest()) == hexEncode(sha256("hello" as byte[])));
    hash.update("!" as byte[]);
    print(hexEncode(hash.digest()) == hexEncode(sha256("hello!" as byte[])));
    return 0;
}
```

```text output
true
true
```

The repository's `examples/sha256sum.sqt` uses this to hash files that are read in blocks.

## Proving who sent it: HMAC

An **HMAC** is a digest made with a secret key. Someone who knows the key can check that a message was made by another holder of the key and was not changed.

Compare such codes with `constantTimeEquals`. An ordinary comparison stops at the first difference, and the time it takes can tell an attacker how much was right. Make keys with [`secureBytes`](/random/).

```saqut title="mac.sqt"
import { hmacSha256, hmacSha512, constantTimeEquals } from "hash";
import { hexEncode } from "encoding";

int main() {
    let key : byte[] = "secret key" as byte[];
    let message : byte[] = "pay 10" as byte[];
    let tag : byte[] = hmacSha256(key, message);
    print(hexEncode(tag));
    print(hexEncode(hmacSha512(key, message)).length);

    print(constantTimeEquals(tag, hmacSha256(key, message)).toString());
    print(constantTimeEquals(tag, hmacSha256(key, "pay 1000" as byte[])).toString());
    return 0;
}
```

```text output
3e4423534fe7dfb4cf8ef730e51d674942c8e8ea9cbccc0eef9838df0c19569a
128
true
false
```

## Exercise

Show that the same text gives the same SHA-256 and that changing one letter changes it.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { sha256 } from "hash";
import { hexEncode } from "encoding";

int main() {
    let first : string = hexEncode(sha256("saQut" as byte[]));
    let second : string = hexEncode(sha256("saQut" as byte[]));
    let other : string = hexEncode(sha256("saqut" as byte[]));
    print((first == second).toString());
    print((first == other).toString());
    return 0;
}
```

```text output
true
false
```

</details>
