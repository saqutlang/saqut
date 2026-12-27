---
title: "The Laboratory"
description: "saqut lab runs your program once and shows where its time and memory went."
---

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
