---
title: "encoding, utf8 and latin1"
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

## The encoding module: base64, hex, URL and HTML

Sometimes bytes or text must go where only some characters are allowed. The `encoding` module converts between the forms.

| Signature | What it gives |
|---|---|
| `string base64Encode(data : byte[])` | **base64**: bytes written with letters, digits, `+`, `/` and `=` |
| `Result<byte[]> base64Decode(text : string)` | back to bytes; spaces, line breaks and wrong padding are errors |
| `string base64UrlEncode(data : byte[])` | the form for addresses and file names: `-` and `_`, no `=` |
| `Result<byte[]> base64UrlDecode(text : string)` | back to bytes, with or without `=` |
| `string hexEncode(data : byte[])` | two lower case hexadecimal digits for each byte |
| `Result<byte[]> hexDecode(text : string)` | back to bytes; an odd number of digits or another character is an error |
| `string urlEncode(text : string)` | text for one part of a web address; a space becomes `%20` |
| `Result<string> urlDecode(text : string)` | back to text; `+` stays `+` |
| `string htmlEscape(text : string)` | `& < > " '` written so that a web page shows them as text |
| `string htmlUnescape(text : string)` | the reverse; unknown names stay as they are |

```saqut title="base.sqt"
import { base64Encode, base64Decode, base64UrlEncode, base64UrlDecode, hexEncode, hexDecode } from "encoding";

Result<void> work() {
    let data : byte[] = [251, 255, 0];
    print(base64Encode(data));
    print(base64UrlEncode(data));
    print(base64Decode("+/8A")?.toString());
    print(base64UrlDecode("-_8A")?.toString());
    print(hexEncode(data));
    print(hexDecode("FBff00")?.toString());
    hexDecode("abc")?;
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
+/8A
-_8A
[251, 255, 0]
[251, 255, 0]
fbff00
[251, 255, 0]
hexDecode: wrong length, one digit is left over at byte 2
```

```saqut title="web.sqt"
import { urlEncode, urlDecode, htmlEscape, htmlUnescape } from "encoding";

Result<void> work() {
    print(urlEncode("tea & milk"));
    print(urlDecode("tea%20%26%20milk")?);
    print(htmlEscape("<a href=\"x\">A & B</a>"));
    print(htmlUnescape("&lt;b&gt; &#x41; &unknown;"));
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
tea%20%26%20milk
tea & milk
&lt;a href=&quot;x&quot;&gt;A &amp; B&lt;/a&gt;
<b> A &unknown;
```
