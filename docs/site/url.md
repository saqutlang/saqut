---
title: "url"
description: "Take web addresses apart, join them and build query strings."
tableOfContents:
  maxHeadingLevel: 4
---

A **URL** is a web address. It has parts: a *scheme* (`http`), a *host* (`example.com`), an optional *port*, a *path*, an optional *query* (after `?`) and a *fragment* (after `#`). The `url` module takes addresses apart and builds them. It does not connect anywhere; [`http`](/http/) does that.

## Reference

Names need an import from `"url"`; methods need none.

**Error types**: an entry names the `type` of its [error](/errors/).

### parseUrl

```saqut signature
Result<Url> parseUrl(text : string)
```

Takes an absolute address apart.

**Parameters**

- **text** (`string`): the address

**Errors**: No `scheme://`, no host (only `file` may have none), or a character that is not allowed.

**Error type**: `InvalidData`.

### Url

```saqut signature
struct Url {
    scheme : string;
    user : opt<string>;
    host : string;
    port : opt<int>;
    path : string;
    query : opt<string>;
    fragment : opt<string>;
}
```

A parsed address. `scheme` and `host` are lower case; `path`, `query` and `fragment` stay percent encoded, without `?` and `#`.

**Fields**

- **scheme** (`string`): such as `http`
- **user** (`opt<string>`): the user part, if any
- **host** (`string`): the host; IPv6 without brackets
- **port** (`opt<int>`): the port, if written
- **path** (`string`): `.` and `..` are already resolved
- **query** (`opt<string>`): the part after `?`, if any
- **fragment** (`opt<string>`): the part after `#`, if any

#### Url.toString

```saqut signature
string toString()
```

The address as text.

### resolveUrl

```saqut signature
Result<string> resolveUrl(
    base : string,
    reference : string
)
```

The address that a link means on a page.

**Parameters**

- **base** (`string`): address of the page
- **reference** (`string`): the link, for example a `Location` header

**Errors**: The base or the link is not a valid address.

**Error type**: `InvalidData`.

### parseQuery

```saqut signature
QueryPair[] parseQuery(text : string)
```

The pairs of `a=1&b=2`, decoded, in order and with repeats. A part without `=` has an empty value.

**Parameters**

- **text** (`string`): the query without `?`

### buildQuery

```saqut signature
string buildQuery(pairs : QueryPair[])
```

Builds a query string; a space becomes `+`.

**Parameters**

- **pairs** (`QueryPair[]`): the names and values

### QueryPair

```saqut signature
struct QueryPair {
    name : string;
    value : string;
}
```

One decoded name and value of a query string.

**Fields**

- **name** (`string`): the name
- **value** (`string`): the value

## First example

```saqut title="parts.sqt"
import { parseUrl, Url } from "url";

Result<void> run() {
    let url : Url = parseUrl("HTTP://ada@Example.com:8080/a/b/../c%20d?q=1&x=#top")?;
    print(url.scheme);
    print(url.user ?? "-");
    print(url.host);
    print(url.port);
    print(url.path);
    print(url.query ?? "-");
    print(url.fragment ?? "-");
    print(url.toString());
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
http
ada
example.com
8080
/a/c%20d
q=1&x=
top
http://ada@example.com:8080/a/c%20d?q=1&x=#top
```

## Line by line

`parseUrl(text)` returns a [`Result<Url>`](/errors/). The scheme and host are made lower case, and `.` and `..` in the path are resolved. The path, query and fragment stay as written, with their `%20` codes. `toString()` writes the address as text again.

## Links

```saqut title="resolve.sqt"
import { resolveUrl } from "url";

Result<void> run() {
    let page : string = "http://example.com/docs/guide/intro.html?v=2";
    print(resolveUrl(page, "setup.html")?);
    print(resolveUrl(page, "../api/")?);
    print(resolveUrl(page, "/home")?);
    print(resolveUrl(page, "?v=3")?);
    print(resolveUrl(page, "//other.org/x")?);
    print(resolveUrl(page, "http://third.net/")?);
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
http://example.com/docs/guide/setup.html
http://example.com/docs/api/
http://example.com/home
http://example.com/docs/guide/intro.html?v=3
http://other.org/x
http://third.net/
```

## Query strings

In a query, a space is written `+` and other special bytes as `%XX`. `parseQuery` decodes them, keeps repeated names and gives an empty value to a part without `=`. `buildQuery` encodes.

```saqut title="query.sqt"
import { parseQuery, buildQuery, QueryPair } from "url";

int main() {
    for (const pair : QueryPair in parseQuery("name=Ada+Lovelace&city=%C4%B0zmir&tag=a&tag=b&debug")) {
        print(pair.name + " = [" + pair.value + "]");
    }
    let pairs : QueryPair[] = [{name = "q", value = "cats & dogs"},
                               {name = "page", value = "2"}];
    print(buildQuery(pairs));
    return 0;
}
```

```text output
name = [Ada Lovelace]
city = [İzmir]
tag = [a]
tag = [b]
debug = []
q=cats+%26+dogs&page=2
```

## Common mistakes

Parsing is strict. An address needs `scheme://`, and spaces, non-ASCII bytes and a `%` without two hexadecimal digits are errors. Encode them first, for example with [`urlEncode`](/encoding/).

```saqut title="urlerrors.sqt"
import { parseUrl, Url } from "url";

void attempt(text : string) {
    let url : Url = parseUrl(text) catch e {
        print(e.message);
        return;
    };
    print("ok: " + url.host);
}

int main() {
    attempt("example.com/a");
    attempt("http://example.com/a b");
    attempt("http://example.com:99999/");
    attempt("http://example.com/100%");
    attempt("http://[::1]:80/");
    return 0;
}
```

```text output
parseUrl: expected `scheme://` at the start of "example.com/a"
parseUrl: a space, control byte or non-ASCII byte at byte 20
parseUrl: bad port "99999" in "http://example.com:99999/"
parseUrl: `%` without two hexadecimal digits at byte 22
ok: ::1
```

## Exercise

Print the value of `page` in `http://example.com/search?q=red+apple&page=3`.

<details>
<summary>Answer</summary>

```saqut title="urlans.sqt"
import { parseUrl, parseQuery, Url, QueryPair } from "url";

Result<void> run() {
    let url : Url = parseUrl("http://example.com/search?q=red+apple&page=3")?;
    for (const pair : QueryPair in parseQuery(url.query ?? "")) {
        if (pair.name == "page") {
            print(pair.value);
        }
    }
    return;
}

int main() {
    run() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
3
```

</details>

Next: [cli](/cli-module/).
