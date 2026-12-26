---
title: "ini, dotenv, toml"
description: "Read settings from INI files, .env files and TOML files."
tableOfContents:
  maxHeadingLevel: 4
---

Programs keep their settings (a port, a name, a path) in a file, so that they can be changed without changing the code. saQut reads three common formats:

| Module | Looks like | Use it for |
|---|---|---|
| `ini` | `[section]` and `key = value` lines | simple settings |
| `dotenv` | `NAME=value` lines in a `.env` file | environment variables, secrets |
| `toml` | like INI, with numbers, lists and nested tables | richer settings |

All three parse a `string`. Read a file first with [`fs`](/fs/) and [`utf8`](/encoding/). Mistakes come back as [`Result`](/errors/) errors.

## Reference

Import `loadEnvFile` and `parseEnvFile` from `"dotenv"`, the INI names from `"ini"` and the TOML names from `"toml"`. Methods need none.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### parseIni

```saqut signature
Result<Ini> parseIni(text : string)
```

Reads INI text. The format is described under [INI](/config/#ini).

**Parameters**

- **text** (`string`): the text

**Errors**: A line is malformed or the text has a zero byte; the message names line and column.

**Error type**: `InvalidData`.

### Ini struct

```saqut signature
struct Ini {
    sections : IniNames;
    contents : IniSection[];
}
```

Settings: named sections of keys with text values. It may be sent to a thread.

**Fields**

- **sections** (`IniNames`): used by the module; do not change
- **contents** (`IniSection[]`): used by the module; do not change

#### Ini.get

```saqut signature
opt<string> get(
    section : string,
    key : string
)
```

The value of a key, or `null`.

**Parameters**

- **section** (`string`): section name, `""` for keys before the first section
- **key** (`string`): key name

#### Ini.has

```saqut signature
bool has(section : string, key : string)
```

Says whether the key exists.

**Parameters**

- **section** (`string`): section name, `""` for keys before the first section
- **key** (`string`): key name

#### Ini.sections

```saqut signature
string[] sections()
```

The section names, in order.

#### Ini.keys

```saqut signature
string[] keys(section : string)
```

The keys of a section, in order; empty if there is no such section.

**Parameters**

- **section** (`string`): section name, `""` for keys before the first section

#### Ini.set

```saqut signature
void set(
    section : string,
    key : string,
    value : string
)
```

Sets a value; the section is added if needed.

**Parameters**

- **section** (`string`): section name, `""` for keys before the first section
- **key** (`string`): key name
- **value** (`string`): the value

#### Ini.remove

```saqut signature
void remove(section : string, key : string)
```

Removes a key if it exists; the section stays.

**Parameters**

- **section** (`string`): section name, `""` for keys before the first section
- **key** (`string`): key name

#### Ini.removeSection

```saqut signature
void removeSection(section : string)
```

Removes a section with its keys, if it exists.

**Parameters**

- **section** (`string`): section name, `""` for keys before the first section

#### Ini.toString

```saqut signature
Result<string> toString()
```

The settings as text; comments and layout of the original are not kept.

**Errors**: A name or value set by the program cannot be written.

**Error type**: `InvalidArgument`.

### newIni

```saqut signature
Ini newIni()
```

Empty settings.

### loadEnvFile

```saqut signature
Result<void> loadEnvFile(path : string)
```

Reads a file and sets the variables the environment does not have yet: what the program was started with wins. Of a repeated name the last line counts.

**Parameters**

- **path** (`string`): path of the file

**Errors**: The file cannot be read or has a mistake; then nothing is set.

**Error type**: `InvalidData` for a mistake in the file; otherwise the system's reason.

### parseEnvFile

```saqut signature
Result<EnvEntry[]> parseEnvFile(
    text : string
)
```

Gives the pairs of a `.env` text in order, repeats included. A name has ASCII letters, digits and `_` and does not start with a digit. A line may start with `export`. Nothing is expanded: `$HOME` stays as written. `EnvEntry` comes from [`sys`](/sys/#enventry).

**Parameters**

- **text** (`string`): the text

**Errors**: A line is malformed or the text has a zero byte; the message names line and column.

**Error type**: `InvalidData`.

### parseToml

```saqut signature
Result<Toml> parseToml(text : string)
```

Reads TOML 1.0.0 text strictly and gives its table.

**Parameters**

- **text** (`string`): the text

**Errors**: A syntax mistake, a key defined twice, a number beyond 64 bits, a date that does not exist, over 512 levels, or text that is not UTF-8. The message names line and column.

**Error type**: `LimitReached` for too deep nesting, `InvalidData` for the other cases.

### Toml struct

```saqut signature
struct Toml {
    tag : TomlKind;
    payload : string;
    contents : opt<TomlContents>;
}
```

One TOML value: a table, an array or a single value. It may be sent to a thread.

**Fields**

- **tag** (`TomlKind`): used by the module; do not change
- **payload** (`string`): used by the module; do not change
- **contents** (`opt<TomlContents>`): used by the module; do not change

#### Toml.isString

```saqut signature
bool isString()
```

Says whether the value is a string.

#### Toml.isInt

```saqut signature
bool isInt()
```

Says whether the value is an integer.

#### Toml.isDouble

```saqut signature
bool isDouble()
```

Says whether the value is a float.

#### Toml.isNumber

```saqut signature
bool isNumber()
```

Says whether the value is an integer or a float.

#### Toml.isBool

```saqut signature
bool isBool()
```

Says whether the value is a boolean.

#### Toml.isDate

```saqut signature
bool isDate()
```

Says whether the value is a date, a time or both.

#### Toml.isArray

```saqut signature
bool isArray()
```

Says whether the value is an array.

#### Toml.isTable

```saqut signature
bool isTable()
```

Says whether the value is a table.

#### Toml.asString

```saqut signature
Result<string> asString()
```

This value as a string.

**Errors**: The value is of another kind.

**Error type**: `InvalidData`.

#### Toml.asBool

```saqut signature
Result<bool> asBool()
```

This value as a `bool`.

**Errors**: The value is of another kind.

**Error type**: `InvalidData`.

#### Toml.asInt

```saqut signature
Result<int> asInt()
```

This value as a `int`.

**Errors**: The value is of another kind.

**Error type**: `InvalidData`.

#### Toml.asLong

```saqut signature
Result<long> asLong()
```

This value as a `long`.

**Errors**: The value is of another kind.

**Error type**: `InvalidData`.

#### Toml.asDouble

```saqut signature
Result<double> asDouble()
```

This value as a `double`.

**Errors**: The value is of another kind.

**Error type**: `InvalidData`.

#### Toml.asDate

```saqut signature
Result<string> asDate()
```

This value as a date or time, as the file wrote it.

**Errors**: The value is of another kind.

**Error type**: `InvalidData`.

#### Toml.has

```saqut signature
bool has(name : string)
```

Says whether the table has the key; `false` if the value is not a table.

**Parameters**

- **name** (`string`): the key

#### Toml.get

```saqut signature
Result<Toml> get(name : string)
```

The value of a key. `get("a.b")` asks for a key named `a.b`, not for `b` inside `a`.

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, or the key is missing.

**Error type**: `NotFound` for a missing key, `InvalidData` when the value is not a table.

#### Toml.getString

```saqut signature
Result<string> getString(name : string)
```

[`Toml.get`](/config/#tomlget) followed by [`Toml.asString`](/config/#tomlasstring).

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, the key is missing, or its value is of another kind.

**Error type**: `NotFound` for a missing key, `InvalidData` for another kind.

#### Toml.getBool

```saqut signature
Result<bool> getBool(name : string)
```

[`Toml.get`](/config/#tomlget) followed by [`Toml.asBool`](/config/#tomlasbool).

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, the key is missing, or its value is of another kind.

**Error type**: `NotFound` for a missing key, `InvalidData` for another kind.

#### Toml.getInt

```saqut signature
Result<int> getInt(name : string)
```

[`Toml.get`](/config/#tomlget) followed by [`Toml.asInt`](/config/#tomlasint).

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, the key is missing, or its value is of another kind.

**Error type**: `NotFound` for a missing key, `InvalidData` for another kind.

#### Toml.getLong

```saqut signature
Result<long> getLong(name : string)
```

[`Toml.get`](/config/#tomlget) followed by [`Toml.asLong`](/config/#tomlaslong).

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, the key is missing, or its value is of another kind.

**Error type**: `NotFound` for a missing key, `InvalidData` for another kind.

#### Toml.getDouble

```saqut signature
Result<double> getDouble(name : string)
```

[`Toml.get`](/config/#tomlget) followed by [`Toml.asDouble`](/config/#tomlasdouble).

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, the key is missing, or its value is of another kind.

**Error type**: `NotFound` for a missing key, `InvalidData` for another kind.

#### Toml.getDate

```saqut signature
Result<string> getDate(name : string)
```

[`Toml.get`](/config/#tomlget) followed by [`Toml.asDate`](/config/#tomlasdate).

**Parameters**

- **name** (`string`): the key

**Errors**: The value is not a table, the key is missing, or its value is of another kind.

**Error type**: `NotFound` for a missing key, `InvalidData` for another kind.

#### Toml.items

```saqut signature
Result<Toml[]> items()
```

The values of an array: its own list, not a copy.

**Errors**: The value is not an array.

**Error type**: `InvalidData`.

#### Toml.keys

```saqut signature
Result<string[]> keys()
```

A copy of the keys of a table, in order.

**Errors**: The value is not a table.

**Error type**: `InvalidData`.

#### Toml.count

```saqut signature
Result<int> count()
```

The number of items of an array or keys of a table.

**Errors**: The value is neither.

**Error type**: `InvalidData`.

#### Toml.set

```saqut signature
void set(name : string, value : Toml)
void set(name : string, value : string)
void set(name : string, value : int)
void set(name : string, value : long)
void set(name : string, value : double)
void set(name : string, value : bool)
```

Puts a key into a table.

**Parameters**

- **name** (`string`): the key
- **value** (`Toml` or `string` or `int` or `long` or `double` or `bool`): a `Toml` or a plain value; it is not copied, so a later change shows in the container

**Errors**: Panics if this value is not a table.

#### Toml.push

```saqut signature
void push(value : Toml)
void push(value : string)
void push(value : int)
void push(value : long)
void push(value : double)
void push(value : bool)
```

Appends to an array.

**Parameters**

- **value** (`Toml` or `string` or `int` or `long` or `double` or `bool`): a `Toml` or a plain value; it is not copied, so a later change shows in the container

**Errors**: Panics if this value is not an array.

#### Toml.toString

```saqut signature
Result<string> toString()
```

The value as TOML text; for a table, plain keys first, then sections.

**Errors**: A string is not UTF-8, the tree is deeper than 512, or the text would pass 100 MB.

**Error type**: `InvalidArgument` for a string that is not UTF-8, `LimitReached` for too deep nesting or too long a text.

### newTomlTable

```saqut signature
Toml newTomlTable()
```

An empty table, to build a document.

### newTomlArray

```saqut signature
Toml newTomlArray()
```

An empty array.

## INI

```saqut title="ini.sqt"
import { parseIni, newIni, Ini } from "ini";

Result<void> run() {
    let text : string = "; the server\ntitle = Shop\n[server]\nhost = localhost\n"
                        + "port = 8080\ngreeting = \"  hi  \"\n[user]\nname = Ada\n";
    let ini : Ini = parseIni(text)?;
    print(ini.get("server", "host") ?? "?");
    print(ini.get("", "title") ?? "?");
    print("[" + (ini.get("server", "greeting") ?? "") + "]");
    print(ini.get("server", "missing"));
    print(ini.has("user", "name"));
    print(ini.sections());
    print(ini.keys("server"));

    let port : int = int.parse(ini.get("server", "port") ?? "80")?;
    ini.set("server", "port", (port + 1).toString());
    ini.remove("server", "greeting");
    ini.removeSection("user");
    print(ini.toString()?);

    let fresh : Ini = newIni();
    fresh.set("window", "width", "800");
    print(fresh.toString()?);
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
localhost
Shop
[  hi  ]
null
true
["", "server", "user"]
["host", "port", "greeting"]
title = Shop

[server]
host = localhost
port = 8081

[window]
width = 800

```

Keys before the first `[section]` line are in the section `""`. Names are case sensitive and blanks around names and values are dropped. Lines starting with `;` or `#` are comments. A value may be in single or double quotes to keep its spaces. A repeated key keeps the last value. All values are text; convert numbers with `int.parse`.

## .env

A **`.env` file** holds environment variables: named values that a program gets from the system (see [sys](/sys/)). It is a usual place for passwords, so keep it out of version control.

```saqut title="envparse.sqt"
import { parseEnvFile } from "dotenv";
import { EnvEntry } from "sys";

Result<void> run() {
    let text : string = "# keep secrets out of git\nDB_HOST=db\nexport DB_PORT = 5432\n"
                        + "PASSWORD='p#ss $word'\n";
    for (const entry : EnvEntry in parseEnvFile(text)?) {
        print(entry.name + " = " + entry.value);
    }
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
DB_HOST = db
DB_PORT = 5432
PASSWORD = p#ss $word
```

```saqut title="envload.sqt"
import { loadEnvFile } from "dotenv";
import { env, setEnv } from "sys";
import { writeFile } from "fs";

Result<void> run() {
    writeFile(".env", "APP_NAME=shop\nAPP_PORT=8080\n" as byte[])?;
    setEnv("APP_PORT", "9000")?;
    loadEnvFile(".env")?;
    print(env("APP_NAME") ?? "-");
    print(env("APP_PORT") ?? "-");
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
shop
9000
```

`APP_PORT` was already set, so the file did not change it.

## TOML

TOML has types. The reader follows TOML 1.0.0 strictly. A file becomes a tree of `Toml` values: tables (name to value), arrays and single values.

```saqut title="toml.sqt"
import { parseToml, Toml } from "toml";

Result<void> run() {
    let text : string = "name = \"shop\"\nactive = true\nrate = 1.5\n"
                        + "big = 5000000000\nsince = 2026-12-25\n"
                        + "[server]\nport = 8080\nhosts = [\"a\", \"b\"]\n"
                        + "[[user]]\nname = \"Ada\"\n[[user]]\nname = \"Alan\"\n";
    let config : Toml = parseToml(text)?;
    print(config.getString("name")?);
    print(config.getBool("active")?);
    print(config.getDouble("rate")?);
    print(config.getLong("big")?);
    print(config.getDate("since")?);
    print(config.has("debug"));
    print(config.keys()?);

    let server : Toml = config.get("server")?;
    print(server.getInt("port")?);
    for (const host : Toml in server.get("hosts")?.items()?) {
        print(host.asString()?);
    }
    print(config.get("user")?.count()?);
    for (const user : Toml in config.get("user")?.items()?) {
        print(user.getString("name")?);
    }
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
shop
true
1.5
5000000000
2026-12-25
false
["name", "active", "rate", "big", "since", "server", "user"]
8080
a
b
2
Ada
Alan
```

```saqut title="tomlbuild.sqt"
import { newTomlTable, newTomlArray, Toml } from "toml";

Result<void> run() {
    let root : Toml = newTomlTable();
    root.set("name", "shop");
    root.set("version", 2);
    root.set("public", false);

    let ports : Toml = newTomlArray();
    ports.push(80);
    ports.push(443);
    let server : Toml = newTomlTable();
    server.set("ports", ports);
    root.set("server", server);

    print(root.toString()?);
    print(ports.isArray());
    print(root.isTable());
    print(root.get("name")?.isString());
    print(root.get("version")?.isInt());
    print(root.get("version")?.isNumber());
    print(root.get("version")?.asInt()?);
    return;
}

int main() {
    run() catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
name = "shop"
version = 2
public = false

[server]
ports = [80, 443]

true
true
true
true
true
2
```

## Common mistakes

A mistake in a file says where it is, and asking for the wrong kind of value is an error too:

```saqut title="cfgerrors.sqt"
import { parseIni, Ini } from "ini";
import { parseEnvFile } from "dotenv";
import { parseToml, Toml } from "toml";
import { EnvEntry } from "sys";

Result<void> ini() {
    let file : Ini = parseIni("[server]\nport 80\n")?;
    return;
}

Result<void> dotenv() {
    let entries : EnvEntry[] = parseEnvFile("A=1\n2B=2\n")?;
    return;
}

Result<void> toml() {
    let file : Toml = parseToml("port = 80\nport = 81\n")?;
    return;
}

Result<void> kind() {
    let file : Toml = parseToml("port = \"80\"\n")?;
    print(file.getInt("port")?);
    return;
}

int main() {
    ini() catch e {
        print(e.message);
    };
    dotenv() catch e {
        print(e.message);
    };
    toml() catch e {
        print(e.message);
    };
    kind() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
line 2, column 8: expected '=', found the end of the line
line 2, column 1: expected a name, found '2'
line 2, column 1: the key "port" is defined twice
key "port": expected an integer, found a string
```

## Exercise

Write a function that reads TOML text and returns `port`, or `8080` when the file has none.

<details>
<summary>Answer</summary>

```saqut title="cfgans.sqt"
import { parseToml, Toml } from "toml";

Result<int> port(text : string) {
    let config : Toml = parseToml(text)?;
    if (!config.has("port")) {
        return 8080;
    }
    return config.getInt("port")?;
}

int main() {
    let a : int = port("port = 3000") ?? -1;
    let b : int = port("name = \"x\"") ?? -1;
    print(a);
    print(b);
    return 0;
}
```

```text output
3000
8080
```

</details>

Next: [cli](/cli-module/).
