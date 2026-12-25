---
title: "openssl"
description: "Digests, HMAC and secure random bytes from OpenSSL."
---

The `openssl` module uses OpenSSL's `libcrypto` for digests, HMAC and secure random bytes. It has no encryption and no TLS. The machine that runs the program needs `libcrypto.so.3` or `libcrypto.so.4`; the release package brings a copy for `saqut run`.

The [`hash`](/hash/) module computes SHA-256, SHA-512 and HMAC in saQut itself and needs no library: take it unless there is a reason not to. Take `openssl` for speed on large data, for SHA-3 and for secure random bytes.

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

## Functions

- `Result<byte[]> sha256(data : byte[])`, and `sha512`, `md5`, `sha3_256`
- `Result<byte[]> digest(algorithm : Algorithm, data : byte[])`
- `Result<byte[]> hmacSha256(key : byte[], data : byte[])`
- `Result<byte[]> secureBytes(count : int)`<br />for keys, tokens and salts
- `Result<Hasher> newHasher(algorithm : Algorithm)`<br />for data that comes piece by piece

`Algorithm` is `Sha256`, `Sha512`, `Md5` or `Sha3_256`. MD5 is for old file formats only.

## Hasher

- `Result<void> update(data : byte[])`
- `Result<byte[]> finish()`<br />the digest; the hasher is closed afterwards
- `void close()`

An algorithm that the installed library will not run gives an `Error` of the type `Unsupported`.
