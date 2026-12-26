---
title: "encoding, utf8 and latin1"
description: "Turn text into bytes and bytes into text."
tableOfContents:
  maxHeadingLevel: 4
---

Files and streams carry bytes. An **encoding** says which bytes stand for which letters.

Nothing is converted behind your back: you choose the encoding and call it.

## Reference

Import `encode` and `decode` from `"utf8"` or `"latin1"`; both have the same names.
These names need an import from `"encoding"`.

**Error types**: an entry names the `type` of its [error](/errors/).

### encode

```saqut signature
byte[] encode(text : string)
byte[] encode(text : string)
```

Turns text into bytes.

**Parameters**

- **text** (`string`): the text

**Errors**: `latin1` panics for a letter above U+00FF, which Latin-1 does not have.

### decode

```saqut signature
Result<string> decode(data : byte[])
Result<string> decode(data : byte[])
```

Turns bytes into text.

**Parameters**

- **data** (`byte[]`): the bytes

**Errors**: `utf8`: the bytes are not valid UTF-8; the message says where. `latin1` accepts every byte.

**Error type**: `InvalidData`.

### base64Encode

```saqut signature
string base64Encode(data : byte[])
```

Writes bytes as base64 (letters, digits, `+`, `/`, `=`), without line breaks.

**Parameters**

- **data** (`byte[]`): the bytes

### base64Decode

```saqut signature
Result<byte[]> base64Decode(text : string)
```

Reads padded base64 back to bytes.

**Parameters**

- **text** (`string`): the text

**Errors**: White space, line breaks, wrong length or padding, or another character.

**Error type**: `InvalidData`.

### base64UrlEncode

```saqut signature
string base64UrlEncode(data : byte[])
```

The form for addresses and file names: `-` and `_`, no `=`.

**Parameters**

- **data** (`byte[]`): the bytes

### base64UrlDecode

```saqut signature
Result<byte[]> base64UrlDecode(
    text : string
)
```

Reads that form, with or without `=`.

**Parameters**

- **text** (`string`): the text

**Errors**: As strict as [`base64Decode`](/encoding/#base64decode).

**Error type**: `InvalidData`.

### hexEncode

```saqut signature
string hexEncode(data : byte[])
```

Two lower case hexadecimal digits for every byte.

**Parameters**

- **data** (`byte[]`): the bytes

### hexDecode

```saqut signature
Result<byte[]> hexDecode(text : string)
```

Pairs of hexadecimal digits back to bytes.

**Parameters**

- **text** (`string`): the text

**Errors**: An odd number of digits or another character, also a space or `0x`.

**Error type**: `InvalidData`.

### urlEncode

```saqut signature
string urlEncode(text : string)
```

Text for one part of a web address; a space becomes `%20`.

**Parameters**

- **text** (`string`): the text

### urlDecode

```saqut signature
Result<string> urlDecode(text : string)
```

Turns `%XX` back into bytes; `+` stays `+`.

**Parameters**

- **text** (`string`): the text

**Errors**: A `%` without two hexadecimal digits, or a result that is not UTF-8.

**Error type**: `InvalidData`.

### htmlEscape

```saqut signature
string htmlEscape(text : string)
```

Rewrites `& < > " '` so that a web page shows them as text.

**Parameters**

- **text** (`string`): the text

### htmlUnescape

```saqut signature
string htmlUnescape(text : string)
```

The reverse, also numeric references such as `&#39;`; unknown names stay.

**Parameters**

- **text** (`string`): the text

## First example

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
