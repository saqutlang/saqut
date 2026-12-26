---
title: "log"
description: "Write timestamped messages with levels, to standard error or to a file."
tableOfContents:
  maxHeadingLevel: 4
---

A **log** is the list of messages a program writes about what it is doing. The `log` module puts the time and a **level** in front of each one. A level says how serious it is: `Debug`, `Info`, `Warn`, `Error`.

## Reference

`LogLevel`, `Logger`, `newLogger` and `logToFile` need an import from `"log"`; methods need none. A line that cannot be written to the file goes to standard error with the reason, and the program continues.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### newLogger

```saqut signature
Logger newLogger(level : LogLevel)
```

A logger to standard error. The level word is colored when standard error is a terminal and `NO_COLOR` is not set.

**Parameters**

- **level** (`LogLevel`): lines below it are dropped

### logToFile

```saqut signature
Result<Logger> logToFile(path : string)
Result<Logger> logToFile(
    path : string,
    level : LogLevel
)
```

A logger that appends to a file, creating it; without colors.

**Parameters**

- **path** (`string`): the file
- **level** (`LogLevel`): the default is `Info`

**Errors**: The file cannot be opened.

**Error type**: The system's reason.

### Logger

```saqut signature
struct Logger {
    level : LogLevel;
    fields : string;
    file : opt<File>;
    colored : bool;
}
```

Where lines go and from which level. It may be sent to a thread.

**Fields**

- **level** (`LogLevel`): the lowest level written
- **fields** (`string`): the text [`Logger.with`](/log/#loggerwith) collected
- **file** (`opt<File>`): the file, `null` for standard error
- **colored** (`bool`): whether the level word is colored

#### Logger.with

```saqut signature
Logger with(key : string, value : string)
Logger with(key : string, value : int)
Logger with(key : string, value : long)
Logger with(key : string, value : double)
Logger with(key : string, value : bool)
```

A new logger whose lines end with `key=value`; the old one does not change.

**Parameters**

- **key** (`string`): field name
- **value** (`string` or `int` or `long` or `double` or `bool`): field value

#### Logger.debug

```saqut signature
void debug(message : string)
```

Writes one line at level `Debug`; nothing if the logger starts higher.

**Parameters**

- **message** (`string`): the text of the line

#### Logger.info

```saqut signature
void info(message : string)
```

Writes one line at level `Info`; nothing if the logger starts higher.

**Parameters**

- **message** (`string`): the text of the line

#### Logger.warn

```saqut signature
void warn(message : string)
```

Writes one line at level `Warn`; nothing if the logger starts higher.

**Parameters**

- **message** (`string`): the text of the line

#### Logger.error

```saqut signature
void error(message : string)
```

Writes one line at level `Error`; nothing if the logger starts higher.

**Parameters**

- **message** (`string`): the text of the line

#### Logger.isEnabled

```saqut signature
bool isEnabled(level : LogLevel)
```

Says whether a line of this level would be written; use it to skip useless work.

**Parameters**

- **level** (`LogLevel`): the level

#### Logger.close

```saqut signature
void close()
```

Closes the file of this logger and of those made from it with `with`; standard error stays open.

### LogLevel

```saqut signature
enum LogLevel {
    Debug,
    Info,
    Warn,
    Error
}
```

How serious a line is.

**Values**

- **Debug**: details
- **Info**: normal events
- **Warn**: something odd
- **Error**: a failure

## First example

```saqut fragment title="first.sqt"
import { newLogger, Logger, LogLevel } from "log";

int main() {
    let log : Logger = newLogger(LogLevel.Info);
    log.debug("cache is empty");
    log.info("server started");
    log.with("port", 8080).with("host", "local host").warn("slow request");
    log.error("disk full");
    return 0;
}
```

It writes to [standard error](/standard-streams/):

```text
[2026-12-25T10:20:10Z] INFO  server started
[2026-12-25T10:20:10Z] WARN  slow request port=8080 host="local host"
[2026-12-25T10:20:10Z] ERROR disk full
```

The time is in UTC and differs on every run.

## Line by line

- `newLogger(LogLevel.Info)` makes a logger that drops anything below `Info`. That is why `debug` wrote nothing.
- `info`, `warn`, `error` and `debug` write one line.
- `with(key, value)` returns a new logger whose lines end with `key=value`. The old logger does not change. The value can be a `string`, `int`, `long`, `double` or `bool`.

The level word is colored when standard error is a terminal and `NO_COLOR` is not set.

## Writing to a file

The examples below read the file back and cut off the time, so that the output is the same every time.

```saqut title="logfile.sqt"
import { logToFile, Logger, LogLevel } from "log";
import { readFile } from "fs";
import { decode } from "utf8";

Result<void> run() {
    let log : Logger = logToFile("app.log", LogLevel.Debug)?;
    let request : Logger = log.with("user", "ada").with("id", 7);
    log.debug("starting");
    request.info("login");
    request.with("ok", false).with("seconds", 1.5).warn("retry");
    log.error("two\nlines");
    log.close();

    // the first 23 characters are the time, which differs on every run
    let text : string = decode(readFile("app.log")?)?;
    for (const line : string in text.trim().split("\n")) {
        print(line.slice(23, line.length));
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
DEBUG starting
INFO  login user=ada id=7
WARN  retry user=ada id=7 ok=false seconds=1.5
ERROR two\nlines
```

Each call writes exactly one line. Line breaks and other control characters in a message are written as `\n` and the like, so a text from outside cannot forge a second line. A value with spaces is put in quotes.

If a line cannot be written to the file, it goes to standard error with the reason, and the program continues.

## Threads

A logger can be given to another [thread](/threads/). Lines from different threads never mix. Write `copy` when you give it away and still want to use it:

```saqut title="logthread.sqt"
import { logToFile, Logger, LogLevel } from "log";
import { readFile } from "fs";
import { decode } from "utf8";

void work(log : Logger, done : channel<int>) {
    log.info("worker ran");
    done.send(0);
}

Result<void> run() {
    let log : Logger = logToFile("app.log")?;
    print(log.isEnabled(LogLevel.Debug));
    print(log.isEnabled(LogLevel.Error));
    log.debug("not written: the file logger starts at Info");

    let done : channel<int> = channel<int>(1);
    spawn work(log.with("thread", "a"), done);
    done.receive();
    log.close();

    let text : string = decode(readFile("app.log")?)?;
    print(text.trim().slice(23, text.trim().length));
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
false
true
INFO  worker ran thread=a
```
## Common mistake

The folder of the log file must exist:

```saqut title="logfail.sqt" exit=1
import { logToFile, Logger } from "log";

int main() {
    let log : Logger = logToFile("missing/app.log") catch e {
        print(e.message);
        return 1;
    };
    log.info("never");
    return 0;
}
```

```text output
openAppend "missing/app.log": No such file or directory
```

## Exercise

Make a file logger with the field `app=demo`, write a warning and print it without the time.

<details>
<summary>Answer</summary>

```saqut title="logans.sqt"
import { logToFile, Logger } from "log";
import { readFile } from "fs";
import { decode } from "utf8";

Result<void> run() {
    let log : Logger = logToFile("demo.log")?.with("app", "demo");
    log.warn("low memory");
    log.close();
    let text : string = decode(readFile("demo.log")?)?.trim();
    print(text.slice(23, text.length));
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
WARN  low memory app=demo
```

</details>

Next: [config](/config/).
