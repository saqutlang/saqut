---
title: "The saqut Command"
description: "One program, saqut, runs, checks, builds and measures your code."
---

Every task is a command of one program, `saqut`. The one you will use most is `run`:

```sh
saqut run app.sqt
```

`saqut app.sqt` is a shorter way to write the same thing.

## The order

```text
saqut [command] [file] [flags]
```

The command comes first, then the file, then the flags. A flag is a word that starts with `-` and changes how the command works. `saqut help` lists all of this in the terminal.

## Commands

| Command | What it does |
|---|---|
| `saqut run app.sqt` | compiles and runs the program |
| `saqut check app.sqt` | shows the errors, runs nothing |
| `saqut build app.sqt -o app` | makes an executable file |
| `saqut bench app.sqt` | runs the program several times and shows how long it takes |
| `saqut ir app.sqt` | shows the code the compiler produced |
| `saqut exec "3 + 4 * 2"` | runs code written on the command line |
| `saqut docs` | shows this documentation in the terminal |
| `saqut lsp`, `saqut dap` | used by [editors](/editor-setup/), not by you |

The examples below use this program:

```saqut title="app.sqt"
int square(x : int) {
    return x * x;
}

int main() {
    let total : int = 0;
    for (let i : int = 1; i <= 10; i += 1) {
        total += square(i);
    }
    print(total);
    return 0;
}
```

```text output
385
```

## Check without running

`check` looks for errors in the file and in everything it imports. When there is no error it prints nothing.

```saqut title="broken.sqt"
int main() {
    let age : int = "ten";
    print(age);
    return 0;
}
```

```text error
broken.sqt:2:21: error: cannot initialize int variable `age` with string
```

The numbers are the line and the column: line 2, column 21. The file needs a `main` function, as with `run`.

## Make an executable

```sh
saqut build app.sqt -o app
./app
```

`-o` gives the name of the new file and is required. Without it no file is made and you get an error. The new file runs on its own: `saqut` is not needed to start it.

You do not need a C++ compiler or any other tool for this; everything `build` needs comes with `saqut`.

## Measure the time

```sh
saqut bench app.sqt
```

```text
app.sqt: 10 runs at -O3
  min     1.6 ms
  median  1.8 ms
  max     1.9 ms
```

The program runs 10 times. `min` is the shortest run, `max` the longest, and `median` the one in the middle. Your numbers will differ. Compiling is not part of the time, and what the program prints is not shown. If the program ends with an exit code other than 0, nothing is measured.

## Run code from the command line

`exec` runs the text you give it. When the text has no `return`, the value of the last line is printed:

```sh
saqut exec "3 + 4 * 2"
```

```text
11
```

A `for` that [yields](/yield/) gives an array:

```sh
saqut exec 'for (let i : int = 0; i < 5; i += 1) { yield i * i; }'
```

```text
[0, 1, 4, 9, 16]
```

Put the text in single quotes when it contains `"` or `$`, so that the terminal leaves it alone. The text can import modules and define functions:

```sh
saqut exec 'import { readFile } from "fs"; readFile("app.sqt")?.length'
```

If the last line has no value, as with `print("hello")`, nothing is added to the output. Structs and objects are not printed.

When the text has a `return`, it behaves like the inside of `main`: only `print` writes to the screen and `return` gives the exit code. A `return` inside a function you define in the text does not count.

## Read the documentation

`docs` opens these pages in the terminal, without a browser or an internet connection. Alone, it lists the topics:

```sh
saqut docs
```

With a topic it shows that page; with the name of a function it shows how to call it and what it does:

```sh
saqut docs fs
saqut docs readFile
```

Upper and lower case do not matter: `saqut docs readfile` finds the same function. Words of the language, such as `if` or `mutex`, lead to their pages too. The text is in English.

## See the produced code

`ir` shows what the compiler made of your functions, after optimization. It is useful when you are curious about speed; you do not need it to write programs. `--fn` picks one function:

```sh
saqut ir app.sqt --fn square
```

```text
define i32 @sqt.square(i32 %x) local_unnamed_addr #1 {
entry:
  %t1 = mul i32 %x, %x
  ret i32 %t1
}
```

With `--asm` you see the instructions of the processor instead. A method is written with its class: `--fn Dog.speak`.

## Flags

| Flag | What it does |
|---|---|
| `-o <output>` | name of the executable (`build`) |
| `-O0`, `-O1`, `-O2`, `-O3` | how much to optimize; `-O3` is the default |
| `--fn <name>` | only this function (`ir`) |
| `--asm` | processor instructions (`ir`) |
| `--debug` | debug information and extra checks while running |
| `--` | what follows goes to your program |
| `--help`, `--version` | the help text, the version |

An unknown flag is an error; it is never ignored.

## Arguments for your program

Everything before `--` belongs to `saqut`; everything after it belongs to your program:

```sh
saqut run args.sqt --debug -- input.txt --fast
```

Here `--debug` is read by `saqut`. `input.txt` and `--fast` go to the program. Only the first `--` is removed; later ones reach the program unchanged.

The program reads them with `args` from [`sys`](/sys/):

```saqut title="args.sqt"
import { args } from "sys";

int main() {
    for (const a : string in args()) {
        print(a);
    }
    print(args().length);
    return 0;
}
```

```text output
0
```

Started without arguments, it prints `0`. With the command above it prints `input.txt`, `--fast` and `2`.

An executable made with `build` needs no `--`: `./app input.txt --fast`.

## Exit codes

| Code | Meaning |
|---|---|
| what `main` returns | the program ran |
| `1` | the program has a compile error |
| `2` | the command is written wrong or the file cannot be read |
| `101` | the program stopped with a [panic](/errors/) |
