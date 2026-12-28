---
title: "json"
description: "Read and write JSON, a common text format for data."
tableOfContents:
  maxHeadingLevel: 4
---

**JSON** is a text format that many programs use to exchange data. It has numbers, texts, `true`, `false`, `null`, lists `[...]` and objects `{...}`, which are lists of named values. The `json` module reads it into a `Json` value and writes it back.

## Quick answers

| I want to… | Use |
|---|---|
| read JSON text | [`parseJson`](/json/#parsejson) |
| get one field | [`Json.getString`](/json/#jsongetstring), [`Json.getInt`](/json/#jsongetint) |
| walk through a list | [`Json.items`](/json/#jsonitems) |
| build JSON | [`newJsonObject`](/json/#newjsonobject), [`Json.set`](/json/#jsonset) |
| write it as text | [`Json.toString`](/json/#jsontostring) |

## First example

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

## Reference

Every name the `json` module exports. Methods need no import.

**Error types**: an entry names the `type` of its [error](/errors/).

### parseJson

```saqut signature
Result<Json> parseJson(text : string)
```

Reads a whole text as one JSON value. The text must follow the standard: no comments, no comma after the last item, no name twice in an object, no byte order mark, at most 512 levels.

**Parameters**

- **text** (`string`): the JSON text

**Returns**: a [`Json`](/json/#json).

**Errors**: The text is not valid JSON; the message names the line, the column and what was expected.

**Error type**: `LimitReached` for more than 512 levels, `InvalidData` for the other cases.

### newJsonObject

```saqut signature
Json newJsonObject()
```

Makes an empty object.

**Returns**: a [`Json`](/json/#json).

### newJsonArray

```saqut signature
Json newJsonArray()
```

Makes an empty list.

**Returns**: a [`Json`](/json/#json).

### Json

```saqut signature
struct Json {
    tag : JsonKind;
    payload : string;
    contents : opt<JsonContents>;
}
```

One JSON value: a number, a text, `true`, `false`, `null`, a list or an object. Get one from [`parseJson`](/json/#parsejson), [`newJsonObject`](/json/#newjsonobject) or [`newJsonArray`](/json/#newjsonarray). The type has no fields for you to use.

**Fields**

- **tag** (`JsonKind`): used by the library
- **payload** (`string`): used by the library
- **contents** (`opt<JsonContents>`): used by the library

#### Json.isNull

```saqut signature
bool isNull()
```

Is the value `null`?

**Returns**: `true` or `false`.

#### Json.isBool

```saqut signature
bool isBool()
```

Is the value `true` or `false`?

**Returns**: `true` or `false`.

#### Json.isNumber

```saqut signature
bool isNumber()
```

Is the value a number?

**Returns**: `true` or `false`.

#### Json.isString

```saqut signature
bool isString()
```

Is the value a text?

**Returns**: `true` or `false`.

#### Json.isArray

```saqut signature
bool isArray()
```

Is the value a list?

**Returns**: `true` or `false`.

#### Json.isObject

```saqut signature
bool isObject()
```

Is the value an object?

**Returns**: `true` or `false`.

#### Json.asString

```saqut signature
Result<string> asString()
```

Gives the text.

**Returns**: the text.

**Errors**: The value is not a text.

**Error type**: `InvalidData`.

#### Json.asBool

```saqut signature
Result<bool> asBool()
```

Gives the `bool`.

**Returns**: the value.

**Errors**: The value is not `true` or `false`.

**Error type**: `InvalidData`.

#### Json.asInt

```saqut signature
Result<int> asInt()
```

Gives the number as an `int`. A number keeps its text until you ask, so nothing is rounded on the way.

**Returns**: the number.

**Errors**: The value is not a number, is written with a point or an exponent, or does not fit an `int`.

**Error type**: `InvalidData`.

#### Json.asLong

```saqut signature
Result<long> asLong()
```

Like [`Json.asInt`](/json/#jsonasint), as a `long`.

**Returns**: the number.

**Errors**: The value is not a number, is written with a point or an exponent, or does not fit a `long`.

**Error type**: `InvalidData`.

#### Json.asDouble

```saqut signature
Result<double> asDouble()
```

Gives the number as a `double`.

**Returns**: the number.

**Errors**: The value is not a number.

**Error type**: `InvalidData`.

#### Json.has

```saqut signature
bool has(name : string)
```

Is there a field with this name?

**Parameters**

- **name** (`string`): the field name

**Returns**: `true` or `false`; `false` when the value is not an object.

#### Json.get

```saqut signature
Result<Json> get(name : string)
```

Gives the value of a field.

**Parameters**

- **name** (`string`): the field name

**Returns**: a [`Json`](/json/#json).

**Errors**: The value is not an object, or the field is missing.

**Error type**: `NotFound` for a missing field, `InvalidData` when the value is not an object.

#### Json.getString

```saqut signature
Result<string> getString(name : string)
```

[`Json.get`](/json/#jsonget) and [`Json.asString`](/json/#jsonasstring) in one step.

**Parameters**

- **name** (`string`): the field name

**Returns**: the text.

**Errors**: The field is missing or is not a text, or the value is not an object.

**Error type**: `NotFound` for a missing field, `InvalidData` for another kind.

#### Json.getBool

```saqut signature
Result<bool> getBool(name : string)
```

[`Json.get`](/json/#jsonget) and [`Json.asBool`](/json/#jsonasbool) in one step.

**Parameters**

- **name** (`string`): the field name

**Returns**: the value.

**Errors**: As for [`Json.get`](/json/#jsonget) and [`Json.asBool`](/json/#jsonasbool).

**Error type**: `NotFound` for a missing field, `InvalidData` for another kind.

#### Json.getInt

```saqut signature
Result<int> getInt(name : string)
```

[`Json.get`](/json/#jsonget) and [`Json.asInt`](/json/#jsonasint) in one step.

**Parameters**

- **name** (`string`): the field name

**Returns**: the number.

**Errors**: As for [`Json.get`](/json/#jsonget) and [`Json.asInt`](/json/#jsonasint).

**Error type**: `NotFound` for a missing field, `InvalidData` for another kind.

#### Json.getLong

```saqut signature
Result<long> getLong(name : string)
```

[`Json.get`](/json/#jsonget) and [`Json.asLong`](/json/#jsonaslong) in one step.

**Parameters**

- **name** (`string`): the field name

**Returns**: the number.

**Errors**: As for [`Json.get`](/json/#jsonget) and [`Json.asLong`](/json/#jsonaslong).

**Error type**: `NotFound` for a missing field, `InvalidData` for another kind.

#### Json.getDouble

```saqut signature
Result<double> getDouble(name : string)
```

[`Json.get`](/json/#jsonget) and [`Json.asDouble`](/json/#jsonasdouble) in one step.

**Parameters**

- **name** (`string`): the field name

**Returns**: the number.

**Errors**: As for [`Json.get`](/json/#jsonget) and [`Json.asDouble`](/json/#jsonasdouble).

**Error type**: `NotFound` for a missing field, `InvalidData` for another kind.

#### Json.items

```saqut signature
Result<Json[]> items()
```

Gives the values of a list. It is the list's own array, so a later `push` shows in it.

**Returns**: an array of [`Json`](/json/#json).

**Errors**: The value is not a list.

**Error type**: `InvalidData`.

#### Json.keys

```saqut signature
Result<string[]> keys()
```

Gives the field names of an object, in the order they were read or set.

**Returns**: a new array of names.

**Errors**: The value is not an object.

**Error type**: `InvalidData`.

#### Json.count

```saqut signature
Result<int> count()
```

Counts the items of a list or the fields of an object.

**Returns**: the number.

**Errors**: The value is neither a list nor an object.

**Error type**: `InvalidData`.

#### Json.set

```saqut signature
void set(name : string, value : Json)
void set(name : string, value : string)
void set(name : string, value : int)
void set(name : string, value : long)
void set(name : string, value : double)
void set(name : string, value : bool)
```

Puts a field into an object, or replaces it. A `Json` value is not copied: changing it later changes what the object holds.

**Parameters**

- **name** (`string`): the field name
- **value** (`Json` or `string` or `int` or `long` or `double` or `bool`): the new value

Calling it on a value that is not an object stops the program with a [panic](/errors/).

#### Json.push

```saqut signature
void push(value : Json)
void push(value : string)
void push(value : int)
void push(value : long)
void push(value : double)
void push(value : bool)
```

Adds a value to the end of a list. A `Json` value is not copied.

**Parameters**

- **value** (`Json` or `string` or `int` or `long` or `double` or `bool`): the value to add

Calling it on a value that is not a list stops the program with a [panic](/errors/).

#### Json.setNull

```saqut signature
void setNull(name : string)
```

Sets a field to `null`.

**Parameters**

- **name** (`string`): the field name

It panics on a value that is not an object, like [`Json.set`](/json/#jsonset).

#### Json.pushNull

```saqut signature
void pushNull()
```

Adds `null` to the end of a list.

It panics on a value that is not a list, like [`Json.push`](/json/#jsonpush).

#### Json.toString

```saqut signature
Result<string> toString()
```

Writes the value as JSON without spaces.

**Returns**: the text.

**Errors**: A text or a name is not UTF-8, a number is infinite or "not a number", or there are more than 512 levels, which includes a list that holds itself.

**Error type**: `InvalidArgument` for a text that is not UTF-8 or a number that cannot be written, `LimitReached` for more than 512 levels.

#### Json.toPrettyString

```saqut signature
Result<string> toPrettyString()
```

Like [`Json.toString`](/json/#jsontostring), with one field or item per line, indented by two spaces.

**Returns**: the text.

**Errors**: As for [`Json.toString`](/json/#jsontostring).

**Error type**: `InvalidArgument` for a text that is not UTF-8 or a number that cannot be written, `LimitReached` for more than 512 levels.

## Reading

There is no automatic mapping between JSON and a `struct`: you read and write the fields one by one.

In the reference: [`parseJson`](/json/#parsejson).

The text must follow the JSON standard: no comments, no comma after the last item, no name twice in an object, no byte order mark, at most 512 levels of nesting.

`Json` is the type of every value. These members ask what a value is, and none of them fails: [`Json.isNull`](/json/#jsonisnull), [`Json.isBool`](/json/#jsonisbool), [`Json.isNumber`](/json/#jsonisnumber), [`Json.isString`](/json/#jsonisstring), [`Json.isArray`](/json/#jsonisarray), [`Json.isObject`](/json/#jsonisobject).

These give the value itself and fail when it is another kind: [`Json.asString`](/json/#jsonasstring), [`Json.asBool`](/json/#jsonasbool), [`Json.asInt`](/json/#jsonasint), [`Json.asLong`](/json/#jsonaslong), [`Json.asDouble`](/json/#jsonasdouble).

`asInt` and `asLong` accept only a number written without a point or an exponent that fits the type. A number keeps its text until you ask for a type, so nothing is rounded on the way.

For an object: [`Json.has`](/json/#jsonhas), [`Json.get`](/json/#jsonget), [`Json.getString`](/json/#jsongetstring), [`Json.getBool`](/json/#jsongetbool), [`Json.getInt`](/json/#jsongetint), [`Json.getLong`](/json/#jsongetlong), [`Json.getDouble`](/json/#jsongetdouble), [`Json.keys`](/json/#jsonkeys).

For a list or an object: [`Json.items`](/json/#jsonitems), [`Json.count`](/json/#jsoncount).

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

In the reference: [`newJsonObject`](/json/#newjsonobject), [`newJsonArray`](/json/#newjsonarray), [`Json.set`](/json/#jsonset), [`Json.push`](/json/#jsonpush), [`Json.setNull`](/json/#jsonsetnull), [`Json.pushNull`](/json/#jsonpushnull), [`Json.toString`](/json/#jsontostring), [`Json.toPrettyString`](/json/#jsontoprettystring).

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
