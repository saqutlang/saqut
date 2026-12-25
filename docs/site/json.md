---
title: "json"
description: "Read and write JSON, a common text format for data."
---

**JSON** is a text format that many programs use to exchange data. It has numbers, texts, `true`, `false`, `null`, lists `[...]` and objects `{...}`, which are lists of named values. The `json` module reads it into a `Json` value and writes it back.

```saqut title="first.sqt"
import { parseJson, Json } from "json";

Result<void> work() {
    // in a saQut string `{` and `}` are written twice
    let city : Json = parseJson("{{\"name\": \"London\", \"people\": 8800000}}")?;
    print(city.getString("name")?);
    print(city.getInt("people")?);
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
London
8800000
```

`parseJson` returns a [`Result`](/errors/), because the text may be wrong. `getString` and `getInt` read one field of an object and fail when it is missing or of another kind.

In a saQut [string](/strings/), `{` and `}` are written twice. A text that comes from a file or the network is used as it is.

## Reading

- `Result<Json> parseJson(text : string)`<br />the whole text as one value; the error names the line and the column

The text must follow the JSON standard: no comments, no comma after the last item, no name twice in an object, no byte order mark, at most 512 levels of nesting.

`Json` is the type of every value. These members ask what a value is, and none of them fails:

- `bool isNull()`, `bool isBool()`, `bool isNumber()`, `bool isString()`, `bool isArray()`, `bool isObject()`

These give the value itself and fail when it is another kind:

- `Result<string> asString()`, `Result<bool> asBool()`, `Result<int> asInt()`, `Result<long> asLong()`, `Result<double> asDouble()`

`asInt` and `asLong` accept only a number written without a point or an exponent that fits the type. A number keeps its text until you ask for a type, so nothing is rounded on the way.

For an object:

- `bool has(name : string)`<br />is there a field with this name; `false` for a value that is not an object
- `Result<Json> get(name : string)`<br />the value of a field
- `getString`, `getBool`, `getInt`, `getLong`, `getDouble`, each with `(name : string)`<br />`get` and the matching `as...` in one step
- `Result<string[]> keys()`<br />the names, in the order they were read or set

For a list or an object:

- `Result<Json[]> items()`<br />the values of a list; it is the list's own array, so `push` shows in it
- `Result<int> count()`<br />number of items or fields

```saqut title="read.sqt"
import { parseJson, Json } from "json";

Result<void> work() {
    let data : Json = parseJson("{{\"big\": 5000000000, \"ratio\": 0.5, \"open\": true, \"note\": null, \"tags\": [\"a\", \"b\"]}}")?;
    print(data.getLong("big")?.toString());
    print(data.getDouble("ratio")?.toString());
    print(data.getBool("open")?.toString());
    print(data.has("missing").toString());

    let note : Json = data.get("note")?;
    print(note.isNull().toString());

    for (const name : string in data.keys()?) {
        print(name);
    }
    let tags : Json = data.get("tags")?;
    print(tags.count()?);
    for (const tag : Json in tags.items()?) {
        print(tag.asString()?);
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
5000000000
0.5
true
false
true
big
ratio
open
note
tags
2
a
b
```

A list can hold different kinds:

```saqut title="kinds.sqt"
import { parseJson, Json } from "json";

string kind(value : Json) {
    if (value.isNull()) { return "null"; }
    if (value.isBool()) { return "bool " + (value.asBool() ?? false).toString(); }
    if (value.isNumber()) { return "number " + (value.asDouble() ?? 0.0).toString(); }
    if (value.isString()) { return "string " + (value.asString() ?? ""); }
    if (value.isArray()) { return "array"; }
    if (value.isObject()) { return "object"; }
    return "?";
}

Result<void> work() {
    let list : Json = parseJson("[null, false, 2.5, \"hi\", [], {{}}, 7, 5000000000]")?;
    let items : Json[] = list.items()?;
    for (const item : Json in items) {
        print(kind(item));
    }
    print(items[6].asInt()?);
    print(items[7].asLong()?.toString());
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
null
bool false
number 2.5
string hi
array
object
number 7
number 5e+09
7
5000000000
```

## Writing

- `Json newJsonObject()`, `Json newJsonArray()`<br />an empty object or list
- `void set(name : string, value)`<br />puts a field into an object, or replaces it
- `void push(value)`<br />adds to the end of a list
- `void setNull(name : string)`, `void pushNull()`<br />the same with `null`
- `Result<string> toString()`<br />the value as JSON without spaces
- `Result<string> toPrettyString()`<br />one field or item per line, indented by two spaces

The value given to `set` and `push` is a `Json`, `string`, `int`, `long`, `double` or `bool`. A `Json` is not copied: changing it later changes what the container holds.

```saqut title="build.sqt"
import { newJsonObject, newJsonArray, Json } from "json";

Result<void> work() {
    let tags : Json = newJsonArray();
    tags.push("new");
    tags.push(3);
    let many : long = 5000000000;
    tags.push(many);
    tags.push(1.5);
    tags.push(true);
    tags.pushNull();

    let item : Json = newJsonObject();
    item.set("name", "pen");
    item.set("count", 4);
    let weight : long = 12;
    item.set("weight", weight);
    item.set("price", 2.5);
    item.set("sold", false);
    item.setNull("note");
    item.set("tags", tags);
    tags.push(newJsonObject());

    print(item.toString()?);
    print(item.toPrettyString()?);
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
{"name":"pen","count":4,"weight":12,"price":2.5,"sold":false,"note":null,"tags":["new",3,5000000000,1.5,true,null,{}]}
{
  "name": "pen",
  "count": 4,
  "weight": 12,
  "price": 2.5,
  "sold": false,
  "note": null,
  "tags": [
    "new",
    3,
    5000000000,
    1.5,
    true,
    null,
    {}
  ]
}
```

`toString` fails for a text that is not UTF-8, for a number that is not finite (infinity or "not a number") and for more than 512 levels, which includes a list that holds itself.

## When something is wrong

```saqut title="errors.sqt"
import { parseJson, Json } from "json";

void show(text : string) {
    let value : Json = parseJson(text) catch e {
        print(e.message);
        return;
    };
    let age : int = value.getInt("age") catch e {
        print(e.message);
        return;
    };
    print(age);
}

int main() {
    show("{{\"age\": 36}}");
    show("{{\"age\": 36,}}");
    show("{{\"age\": \"36\"}}");
    show("{{\"name\": \"Ada\"}}");
    show("[1]");
    return 0;
}
```

```text output
36
line 1, column 12: expected a name after ',', found '}'
field "age": expected an int, found a string
field "age" is missing
field "age": expected an object, found an array
```

Every mistake in the data is an error you can handle. One mistake is in the program instead: calling `set` on a value that is not an object, or `push` on one that is not a list, stops with a [panic](/errors/).

```saqut title="wrong.sqt"
import { newJsonArray, Json } from "json";

int main() {
    let list : Json = newJsonArray();
    list.set("name", "Ada");
    return 0;
}
```

```text panic
panic: the JSON value is not of the kind this operation needs at wrong.sqt:5:5
```

## Exercise

Add up the `price` fields of a list of objects.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { parseJson, Json } from "json";

Result<int> total(text : string) {
    let sum : int = 0;
    for (const item : Json in parseJson(text)?.items()?) {
        sum += item.getInt("price")?;
    }
    return sum;
}

int main() {
    print(total("[{{\"price\": 3}}, {{\"price\": 4}}]") ?? -1);
    return 0;
}
```

```text output
7
```

</details>
