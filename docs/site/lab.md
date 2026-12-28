---
title: "The Laboratory"
description: "saqut lab runs your program once and shows where its time and memory went."
---

*New in 2.0.1.*

`saqut lab` runs your program **once** and measures it from the inside: every call of a function, every wait, every call into a C library. When the program ends, you get a report.

```sh
saqut lab app.sqt
```

The report is printed after your program's output. To keep it in a file instead, name one with `-o`. What follows `--` goes to your program.

```sh
saqut lab app.sqt -o report.txt -- input.csv
```

## Measuring makes the program slower

A measured program is **slower**, sometimes many times slower when it makes a lot of small calls. Read the numbers to see **which part is heavy**, not how fast your program is. For that, use `saqut bench`.

`saqut run` and `saqut build` are **not affected**: they measure nothing and make the same program as before.

## What the report tells you

| Section | What it answers |
|---|---|
| `call tree` | which function called which, how often, and how long it ran or waited |
| `most called functions` | what is called again and again |
| `never reached` | functions that this run did not call |
| `waiting` | which channel or lock made threads wait |
| `calls into C` | how often the program left saQut for a C library |
| `allocations` | which functions make many new values |

A small function is often copied into the function that calls it, so that it runs faster. Its calls are still counted, but its time is shown in the caller.

## Found without running

The last lists of the report come from reading your files, not from the run:

- **never called anywhere in the code**: functions that no other code uses. You can usually delete them. Two functions that only call each other are not found. `main`, and methods that an interface or a base class asks for, are not listed.
- **exported and not called here**: your program does not use them, but a file that imports them could.
- **largest files** and **largest functions**, by number of lines. A very long one is a good place to start splitting.

## When the program is stopped

You also get the report when the program panics, calls `exit`, or is stopped with Ctrl+C, `kill`, a closed terminal (`SIGHUP`) or `SIGQUIT`. After `kill -9` (`SIGKILL`) there is **no report**: the system ends the program at once.

## See it in VS Code

Open a `.sqt` file and press the beaker button next to ▷, or run `saQut: Measure in Laboratory` from the command palette. The program runs in the terminal, and a panel opens beside your code:

- **Over time:** memory, how busy the processor cores were, and what the threads were waiting for.
- **Where the time went:** one box per function. A wide box took a lot of time, and the boxes below it are the functions it called. Click a box to zoom in and open its line.
- **Tables:** channels, mutexes and calls to C functions. Click a place to open it.

When the program ends, each measured function shows its calls and its time above its first line, such as `48 calls, 5.44 s`. Several threads can work at the same time, so this time can be longer than the whole run. The labels go away when you edit the file, or with `saQut: Clear Measurement Labels`.

A function that the compiler merged into its caller has no box of its own; its time counts for the caller. **Stop** ends the program, and so does closing the panel. See [Editor Setup](/editor-setup/) for installing the extension.

## Watch it while it runs

*New in 2.0.1.*

With `--live <path>` the laboratory also keeps a file up to date **while the program runs**. Four times a second it writes a new picture of the measurements to that file, as **JSON**, a common text format for data.

```sh
saqut lab app.sqt --live live.json
```

The file is always replaced as a whole, so a reader never sees half of it. The first picture is written before the program starts; if it cannot be written, the program does not run and the exit code is 2. Measuring makes the program slower here too.

When the program ends, the field `ended` is `true`. This is also so after Ctrl+C or `kill`, unless your program handles or ignores that signal itself. After `kill -9` the last picture stays as it was, with `ended` still `false`, and an unfinished file named `live.json.new.<number>` may be left beside it.

### What is in the file

All times are in milliseconds.

| Field | What it holds |
|---|---|
| `version` | the version of the format, now `2`. The format may change later; check this number |
| `sequence` | grows with every picture |
| `ms` | time since the start |
| `ended` | `true` in the last picture |
| `threads` | the number of green threads |
| `tree` | the call tree: at most 200 entries, those with the most total time. Each has `depth`, `name`, `place`, `calls`, `totalMs`, `selfMs` (without what it called) and `waitedMs` |
| `channels` | at most 50 channels, those that kept threads waiting longest first: `number`, `created`, `capacity`, `sends`, `receives`, `values`, `mostHeld`, the waits of senders and receivers (`senderWaits`, `senderMs`, `receiverWaits`, `receiverMs`), how many wait now (`sendersWaiting`, `receiversWaiting`), the places that waited longest (`senderPlaces`, `receiverPlaces`) and `windows` |
| `otherChannels` | the sum of the channels not in the list |
| `windows` | the waits of the last `1s`, `10s` and `60s`, by kind (for example `sleep` or `channel receive`): `waits` and `ms`. Only waits that have ended are counted here; the windows of a channel also count running ones |
| `workers` | the operating system threads that run your green threads: `index`, `runningMs`, `idleMs`, `idleWhileReadyMs` (idle although a thread was ready to run), `mainsOwn` (kept for `main` alone) |
| `scheduler` | how long ready threads waited for a worker: `readyShare` (percent of the run), `readyWaits`, `readyMs`, `medianMs`, `p99Ms` (99 of 100 waits were shorter), `longestMs`; and how often threads `moved` to another worker, were `taken` from another worker's queue or were `forced` to give up the worker; `standIns` counts extra operating system threads started beside long C calls |
| `externs` | the last 30 calls into C: `atMs`, `ms`, `name`, `place` |
| `externTotals` | per C function since the start: `name`, `calls`, `ms`, `longestMs` |
| `memory` | `allocations` (how many values were made), `bytes` (asked for), `residentBytes` (memory the whole process holds now) |

The calls of a small function that was copied into its caller show up in `calls` a little late.

### Read it with saQut

This program reads the file twice a second until the measured program ends. Start it in a second terminal while the other one runs.

```saqut fragment title="watch.sqt"
import { readFile } from "fs";
import { parseJson, Json } from "json";
import { args } from "sys";
import { sleep } from "thread";

// Prints one line for the picture in the file. The answer is true when the program has ended.
Result<bool> show(path : string) {
    let picture : Json = parseJson(readFile(path)? as string)?;
    if (picture.getInt("version")? != 2) {
        return Error("this reader knows version 2 only");
    }
    let line : string = picture.getDouble("ms")?.toString() + " ms, "
        + picture.getInt("threads")?.toString() + " threads";
    for (const channel : Json in picture.get("channels")?.items()?) {
        line = line + ", channel " + channel.getInt("number")?.toString()
            + ": " + channel.getLong("values")?.toString() + " values";
    }
    print(line);
    return picture.getBool("ended")?;
}

int main() {
    if (args().length != 1) {
        print("usage: saqut watch.sqt -- live.json");
        return 2;
    }
    while (true) {
        let ended : bool = show(args()[0]) catch e {
            print(e.message);
            return 1;
        };
        if (ended) {
            break;
        }
        sleep(500);
    }
    return 0;
}
```

```sh
saqut run watch.sqt -- live.json
```

For a program that sends 300 numbers through a channel, one run printed:

```text
1255.433 ms, 2 threads, channel 1: 124 values
1756.087 ms, 2 threads, channel 1: 174 values
2256.71 ms, 2 threads, channel 1: 223 values
2757.706 ms, 2 threads, channel 1: 273 values
3036.094 ms, 2 threads, channel 1: 300 values
```
