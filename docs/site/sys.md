---
title: "sys"
description: "Environment variables and program arguments."
tableOfContents:
  maxHeadingLevel: 4
---

The `sys` module gives a program what it was started with.

An **environment variable** is a named text the operating system passes to programs. Arguments are written after `--`.

## Reference

Every name needs an import from `"sys"`.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### args

```saqut signature
string[] args()
```

The arguments of the program, without its own name: `saqut run a.sqt -- x y` gives `x`, `y`.

### env

```saqut signature
opt<string> env(name : string)
```

The value of an environment variable; `null` if there is none. An empty value is not `null`.

**Parameters**

- **name** (`string`): the variable

### EnvEntry

```saqut signature
struct EnvEntry {
    name : string;
    value : string;
}
```

One environment variable.

**Fields**

- **name** (`string`): its name
- **value** (`string`): its value

### allEnv

```saqut signature
EnvEntry[] allEnv()
```

Every environment variable, in no particular order.

### setEnv

```saqut signature
Result<void> setEnv(
    name : string,
    value : string
)
```

Sets a variable for this program and for programs it starts afterwards. System libraries inside the program (time zone, name lookup) keep the values it was started with.

**Parameters**

- **name** (`string`): the variable
- **value** (`string`): new value

**Errors**: The system refuses the name or value.

**Error type**: `InvalidArgument` for a name or value that is not allowed; otherwise the system's reason.

### removeEnv

```saqut signature
Result<void> removeEnv(name : string)
```

Removes a variable; a missing one is not an error.

**Parameters**

- **name** (`string`): the variable

**Errors**: The system refuses the name.

**Error type**: `InvalidArgument` for a name or value that is not allowed; otherwise the system's reason.

### executablePath

```saqut signature
Result<string> executablePath()
```

The full path of the running file; with `saqut run` it is saqut itself.

**Errors**: The system cannot tell.

**Error type**: The system's reason.

## First example

```saqut title="use.sqt"
import { env, args } from "sys";

int main() {
    print(env("SAQUT_EXAMPLE") ?? "not set");
    print(args().length);
    for (const argument : string in args()) {
        print(argument);
    }
    return 0;
}
```

```text output
not set
0
```

Run it with arguments after `--` to see them:

```bash
saqut run use.sqt -- apple "two words"
```

```text
not set
2
apple
two words
```

## Changing variables and finding the program

Libraries of the system inside your program, for example the time zone, keep seeing the values the program was started with.

```saqut title="more.sqt"
import { env, allEnv, setEnv, removeEnv, executablePath, EnvEntry } from "sys";

Result<void> work() {
    setEnv("GREETING", "hello")?;
    print(env("GREETING") ?? "not set");
    let found : bool = false;
    for (const entry : EnvEntry in allEnv()) {
        if (entry.name == "GREETING") {
            found = entry.value == "hello";
        }
    }
    print(found.toString());
    removeEnv("GREETING")?;
    print(env("GREETING") ?? "not set");
    print((executablePath()? != "").toString());
    setEnv("A=B", "x")?;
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
hello
true
not set
true
setEnv "A=B": a variable name must not be empty or contain `=`
```
