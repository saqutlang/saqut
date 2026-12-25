---
title: "hash"
description: "Checksums, digests and message authentication codes."
---

A **hash function** turns any amount of bytes into a short value of fixed size, called a hash or **digest**. The same bytes always give the same digest, and a small change gives a completely different one. The `hash` module has these functions.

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

| Function | Result | For |
|---|---|---|
| `uint crc32(data : byte[])` | 32 bit number | finding accidental damage (zlib, gzip, PNG) |
| `ulong fnv1a(data : byte[])` | 64 bit number | hash tables |
| `byte[] md5(data : byte[])` | 16 bytes | old formats only |
| `byte[] sha1(data : byte[])` | 20 bytes | old formats only |
| `byte[] sha256(data : byte[])` | 32 bytes | the usual choice |
| `byte[] sha512(data : byte[])` | 64 bytes | |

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

- `struct Sha256`
- `Sha256 newSha256()`<br />an empty SHA-256
- `void update(data : byte[])`<br />adds the next bytes
- `byte[] digest()`<br />the digest of everything added so far; you can add more afterwards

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

- `byte[] hmacSha256(key : byte[], data : byte[])`<br />32 bytes
- `byte[] hmacSha512(key : byte[], data : byte[])`<br />64 bytes
- `bool constantTimeEquals(a : byte[], b : byte[])`<br />are the bytes the same; the time does not depend on where they differ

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
