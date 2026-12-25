---
title: "ini, dotenv, toml"
description: "Read settings from INI files, .env files and TOML files."
---

Programs keep their settings (a port, a name, a path) in a file, so that they can be changed without changing the code. saQut reads three common formats:

| Module | Looks like | Use it for |
|---|---|---|
| `ini` | `[section]` and `key = value` lines | simple settings |
| `dotenv` | `NAME=value` lines in a `.env` file | environment variables, secrets |
| `toml` | like INI, with numbers, lists and nested tables | richer settings |

All three parse a `string`. Read a file first with [`fs`](/fs/) and [`utf8`](/encoding/). Mistakes come back as [`Result`](/errors/) errors.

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

Members:

- `Ini newIni()`, `Result<Ini> parseIni(text : string)`
- `opt<string> get(section : string, key : string)`, `bool has(section : string, key : string)`
- `string[] sections()`, `string[] keys(section : string)`
- `void set(section : string, key : string, value : string)`, `void remove(section : string, key : string)`, `void removeSection(section : string)`
- `Result<string> toString()`<br />writes the settings back; comments and the layout of the original are not kept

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

- `Result<EnvEntry[]> parseEnvFile(text : string)`<br />gives the pairs in order. `EnvEntry` comes from `sys` and has `name` and `value`. A line may start with `export`. Nothing is expanded: `$HOME` stays as written.

- `Result<void> loadEnvFile(path : string)`<br />reads a file and sets the variables that are not set yet. What the program was started with wins over the file.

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

Reading:

- `Result<Toml> parseToml(text : string)`
- `has(name)`, `Result<Toml> get(name)`<br />`get("a.b")` asks for a key named `a.b`, not for `b` inside `a`
- `getString`, `getBool`, `getInt`, `getLong`, `getDouble`, `getDate`<br />the value of a key, as a `Result`
- `asString`, `asBool`, `asInt`, `asLong`, `asDouble`, `asDate`<br />this value itself
- `items()` of an array, `keys()` of a table, `count()` of either
- `isString`, `isInt`, `isDouble`, `isNumber`, `isBool`, `isDate`, `isArray`, `isTable`

A date or time is kept as the text the file wrote.

Building and writing:

- `Toml newTomlTable()`, `Toml newTomlArray()`
- `set(name, value)` on a table, `push(value)` on an array; the value is a `Toml`, `string`, `int`, `long`, `double` or `bool`
- `Result<string> toString()`

`set` on something that is not a table, or `push` on something that is not an array, stops the program with a panic. A value is not copied when added: a later change to it shows in the container.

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
