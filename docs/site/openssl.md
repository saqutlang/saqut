---
title: "openssl"
description: "Digests, HMAC and secure random bytes from OpenSSL."
tableOfContents:
  maxHeadingLevel: 4
---

A **digest** is a short value of fixed size computed from any amount of bytes; a small change in the data gives a completely different one. The `openssl` module computes digests and HMAC with the OpenSSL library, and makes secure random bytes. It has no encryption and no TLS. To fetch `https://` addresses you do not need this module: the [`http` client](/http/#https) does it (from 2.0.1).

## This module or `hash`?

The [`hash`](/hash/) module computes SHA-256, SHA-512 and HMAC in saQut itself and needs no library. **Take `hash` unless you have a reason not to.** Take `openssl`:

- when you hash large amounts of data and speed matters,
- when you need SHA-3,
- when you need secure random bytes for keys, tokens or salts,
- when you are required to use OpenSSL itself, for example in a FIPS setup.

## Reference

Every name needs an import from `"openssl"`; methods need none.

### sha256

```saqut signature
Result<byte[]> sha256(data : byte[])
```

SHA-256, the usual choice.

**Parameters**

- **data** (`byte[]`): the bytes to hash

**Returns**: the 32 byte digest.

**Errors**: The installed library will not run the algorithm, or it fails.

**Error type**: `Unsupported` for an algorithm that is not there, otherwise `Other`.

### sha512

```saqut signature
Result<byte[]> sha512(data : byte[])
```

SHA-512.

**Parameters**

- **data** (`byte[]`): the bytes to hash

**Returns**: the 64 byte digest.

**Errors**: The installed library will not run the algorithm, or it fails.

**Error type**: `Unsupported` for an algorithm that is not there, otherwise `Other`.

### md5

```saqut signature
Result<byte[]> md5(data : byte[])
```

MD5, for old file formats only; it protects nothing.

**Parameters**

- **data** (`byte[]`): the bytes to hash

**Returns**: the 16 byte digest.

**Errors**: The installed library will not run the algorithm, or it fails.

**Error type**: `Unsupported` for an algorithm that is not there, otherwise `Other`.

### sha3_256

```saqut signature
Result<byte[]> sha3_256(data : byte[])
```

SHA3-256.

**Parameters**

- **data** (`byte[]`): the bytes to hash

**Returns**: the 32 byte digest.

**Errors**: The installed library will not run the algorithm, or it fails.

**Error type**: `Unsupported` for an algorithm that is not there, otherwise `Other`.

### digest

```saqut signature
Result<byte[]> digest(
    algorithm : Algorithm,
    data : byte[]
)
```

The digest with the algorithm you choose.

**Parameters**

- **algorithm** (`Algorithm`): which digest
- **data** (`byte[]`): the bytes to hash

**Returns**: the digest.

**Errors**: The installed library will not run the algorithm, or it fails.

**Error type**: `Unsupported` for an algorithm that is not there, otherwise `Other`.

### hmacSha256

```saqut signature
Result<byte[]> hmacSha256(
    key : byte[],
    data : byte[]
)
```

**HMAC**: a digest that only someone with the same key can compute. It shows who sent a message and that it did not change.

**Parameters**

- **key** (`byte[]`): the secret
- **data** (`byte[]`): the message

**Returns**: the 32 byte code.

**Errors**: The library fails.

**Error type**: `Other`.

### secureBytes

```saqut signature
Result<byte[]> secureBytes(count : int)
```

Random bytes that cannot be guessed, for keys, tokens and salts.

**Parameters**

- **count** (`int`): how many bytes

**Returns**: the bytes.

**Errors**: `count` is negative, or the library fails.

**Error type**: `InvalidArgument` for a negative `count`, otherwise `Other`.

### newHasher

```saqut signature
Result<Hasher> newHasher(
    algorithm : Algorithm
)
```

Starts a digest for data that comes piece by piece.

**Parameters**

- **algorithm** (`Algorithm`): which digest

**Returns**: a [`Hasher`](/openssl/#hasher).

**Errors**: The installed library will not run the algorithm, or it fails.

**Error type**: `Unsupported` for an algorithm that is not there, otherwise `Other`.

### Hasher

```saqut signature
class Hasher {}
```

A digest that is being computed. Made by `newHasher`.

#### Hasher.update

```saqut signature
Result<void> update(data : byte[])
```

Adds the next piece.

**Parameters**

- **data** (`byte[]`): the piece

**Errors**: The hasher is finished or closed, or the library fails.

**Error type**: `Closed` or `Other`.

#### Hasher.finish

```saqut signature
Result<byte[]> finish()
```

Gives the digest of everything that was added, and closes the hasher.

**Returns**: the digest.

**Errors**: The hasher is finished or closed, or the library fails.

**Error type**: `Closed` or `Other`.

#### Hasher.close

```saqut signature
void close()
```

Drops the hasher without a digest. A second call does nothing.

### Algorithm

```saqut signature
enum Algorithm {
    Sha256,
    Sha512,
    Md5,
    Sha3_256
}
```

Which digest to compute.

**Values**

- **Sha256**: SHA-256
- **Sha512**: SHA-512
- **Md5**: MD5, old formats only
- **Sha3_256**: SHA3-256

## First example

`hexEncode` turns the bytes into readable text.

```saqut title="digest.sqt"
import { sha256 } from "openssl";
import { hexEncode } from "encoding";

int main() {
    let digest : byte[] = sha256("abc" as byte[]) catch e {
        print(e.message);
        return 1;
    };
    print(hexEncode(digest).slice(0, 16));
    return 0;
}
```

```text output
ba7816bf8f01cfea
```

## Data in pieces

The pieces give the same digest as the whole.

```saqut title="pieces.sqt"
import { newHasher, sha256, Hasher, Algorithm } from "openssl";
import { hexEncode } from "encoding";

Result<void> work() {
    let hasher : Hasher = newHasher(Algorithm.Sha256)?;
    hasher.update("a" as byte[])?;
    hasher.update("bc" as byte[])?;
    let pieces : string = hexEncode(hasher.finish()?);
    let whole : string = hexEncode(sha256("abc" as byte[])?);
    print(pieces == whole);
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
true
```

## If the library is missing

The module looks for `libcrypto.so.3` when your program starts, and only in programs that import it. The places are, in order:

1. the library places of the system,
2. the folder of your program and its `lib/` folder,
3. the copy that comes inside the saQut package (`saqut run` only).

If none of them has it, the program does not start, and the message names the library and every place that was tried.

`saqut build` does not look into the package. It prints what the program needs, and that library must be installed on the computer that runs the program, or put next to the program or into `lib/` beside it.

OpenSSL 4 (`libcrypto.so.4`) is accepted too.
