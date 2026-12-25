---
title: "log"
description: "Write timestamped messages with levels, to standard error or to a file."
---

A **log** is the list of messages a program writes about what it is doing. The `log` module puts the time and a **level** in front of each one. A level says how serious it is: `Debug`, `Info`, `Warn`, `Error`.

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

## Members

- `Logger newLogger(level : LogLevel)`
- `Result<Logger> logToFile(path : string)`<br />appends to a file, creating it; from `Info`, without colors
- `Result<Logger> logToFile(path : string, level : LogLevel)`
- `Logger with(key : string, value : ...)`
- `void debug(message : string)`, `void info(...)`, `void warn(...)`, `void error(...)`
- `bool isEnabled(level : LogLevel)`<br />would a line of this level be written? Use it to skip work nobody will see
- `void close()`<br />closes the file of the logger (and of loggers made from it with `with`); standard error stays open

`LogLevel` is an [enum](/enums/) with `Debug`, `Info`, `Warn` and `Error`. `Logger` is a [struct](/structs/) with `level`, `fields`, `file` and `colored`.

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
    spawn work(copy log.with("thread", "a"), done);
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

For a file logger made with `with`, write `copy` even when you do not keep it: without it the program stops with `value is still referenced elsewhere`.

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
