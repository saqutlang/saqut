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

The command comes first, then the file, then the flags. A flag is a word that starts with `-` and changes how the command works. A flag may also stand before the command or the file: `saqut --debug app.sqt`. `saqut help` lists all of this in the terminal.

## Commands

| Command | What it does |
|---|---|
| `saqut run app.sqt` | compiles and runs the program |
| `saqut check app.sqt` | shows the errors and warnings of the file and of the files it imports, and (new in 2.0.1) the loops that could be faster; runs nothing; the file needs no `main` |
| `saqut lint app.sqt` | says where the code is hard to read; `saqut lint folder` does every `.sqt` file in it (new in 2.0.1) |
| `saqut fmt app.sqt` | tidies the layout of the file; `saqut fmt folder` does every `.sqt` file in it (new in 2.0.1) |
| `saqut build app.sqt -o app` | makes an executable file |
| `saqut bench app.sqt` | runs the program several times and shows how long it takes |
| `saqut ir app.sqt` | shows the code the compiler produced |
| `saqut lab app.sqt` | runs the program once, measured, and reports where time and memory went (slower than `run`); see [The Laboratory](/lab/) (new in 2.0.1) |
| `saqut exec "3 + 4 * 2"` | runs code written on the command line |
| `saqut docs` | shows this documentation in the terminal |
| `saqut lsp`, `saqut dap` | used by [editors](/editor-setup/), not by you |

The examples below use this program:

```saqut title="app.sqt"
int square(x : int) {
    return x * x;
}

int main() {
    let total = 0;
    for (let i = 1; i <= 10; i += 1) {
        total += square(i);
    }
    print(total);
    return 0;
}
```

```text output
385
```

## Tidy code with fmt

*New in 2.0.1.*

Programs are easier to read when they are all laid out the same way. `saqut fmt` does that for you:

```sh
saqut fmt app.sqt
```

It rewrites the file: four spaces for each level, one space around `+`, `=` and `:`, and lines of at most 100 characters. It only moves blanks and line breaks. Your code and your comments stay as you wrote them. There is one style and nothing to set up.

`saqut fmt --check app.sqt` changes nothing. It prints the files that are not tidy and ends with exit code 1.

A file with a syntax error is not touched: fix the error first. In VS Code, **Format Document** does the same as `saqut fmt`.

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
broken.sqt:2:21: error: cannot initialize int variable `age` with string [TypeMismatch]
  hint: convert explicitly with `as`
```

The numbers are the line and the column: line 2, column 21. The file does not need a `main` function.

A **warning** points at something that is probably a mistake but does not stop the program, such as an [ignored `Result`](/errors/#ignoring-a-result). `check`, `build` and the editor show warnings. `run` shows none: you see only what the program prints, its panics, and the errors that stop it from starting. This is so from 2.0.1; in 2.0.0 `run` printed warnings too.

### Code that does nothing

*New in 2.0.1.*

You get a warning for a local variable or constant that is never read (also when it is only written), for an imported name that is never used, and for code that can never run, such as a line after `return`.

```saqut title="unused.sqt" silent
int main() {
    let total = 0;
    total += 1;
    return 0;
}
```

```text
unused.sqt:2:9: warning: `total` is never read [UnusedVariable]
  hint: remove it, or start its name with `_` to keep it
```

A name that starts with `_` is never reported. Neither are parameters, loop variables and the `e` of `catch e`, or a variable that holds an object of a class, a handle or a channel: such a value may do something when it goes away.

### Loops that could be faster

*New in 2.0.1.*

`check` also builds the program with all optimizations, without running it. Where a loop has to read the same field or global variable from memory again on every turn, it adds a **note**:

```saqut title="slow.sqt"
class Totals {
    public sum : int = 0;
    public step : int = 3;
}

void add(totals : Totals, values : int[]) {
    for (let i = 0; i < values.length; i += 1) {
        totals.sum += values[i] * totals.step;
    }
}

int main() {
    let totals : Totals = new Totals();
    add(totals, [1, 2, 3]);
    print(totals.sum);
    return 0;
}
```

```text output
18
```

```text
slow.sqt:8:9: note: `totals.sum` is read from memory again on every turn of this loop [RereadInLoop]
  hint: copy it into a local before the loop, and store the local back after the loop if the loop changes it
```

Do what the hint says and the note goes away:

```saqut fragment
void add(totals : Totals, values : int[]) {
    let sum = totals.sum;
    const step = totals.step;
    for (let i = 0; i < values.length; i += 1) {
        sum += values[i] * step;
    }
    totals.sum = sum;
}
```

A note is not a mistake: the program is correct and the exit code does not change. Only `check` shows notes; `run`, `build` and the editor do not.

## Look over the style with lint

*New in 2.0.1.*

`check` finds what is wrong. `saqut lint` looks at how the code reads:

```sh
saqut lint app.sqt
```

```text
app.sqt:1:1: the type `point` should begin with a capital letter [type-name]
```

The name in brackets is the rule:

| Rule | It finds |
|---|---|
| `type-name` | a class, struct, enum or interface that begins with a small letter |
| `value-name` | a variable, function, parameter or field that begins with a capital letter (a constant may be all capitals) |
| `long-function` | a function of more than 80 lines |
| `long-file` | a file of more than 1000 lines |
| `many-parameters` | more than 6 parameters |
| `deep-nesting` | `if` and loops more than 4 deep |
| `bool-compare` | `x == true` or `x != false`; write `x` |
| `else-after-jump` | an `else` after a block that ends with `return`, `break` or `continue` |
| `commented-code` | two or more lines of code turned into comments |

`lint` changes nothing and `run` does not care about it. The exit code is 0 when there is nothing to say, 1 when something was found and 2 when a file cannot be read or has a syntax error.

## Make an executable

```sh
saqut build app.sqt -o app
./app
```

`-o` gives the name of the new file and is required. Without it no file is made and you get an error. The new file runs on its own: `saqut` is not needed to start it.

You do not need a C++ compiler or any other tool for this; everything `build` needs comes with `saqut`.

### Choosing the processor

Newer processors have more instructions, and a program that uses them can be faster. But it does not run on an older computer. `--cpu` chooses which processors the executable is made for:

```sh
saqut build app.sqt -o app --cpu v3
```

| Name | The program runs on |
|---|---|
| `v1` | every 64-bit x86 computer; used when you give no `--cpu` |
| `v2`, `v3`, `v4` | newer levels of x86-64; each one adds instructions to the one before |
| `skylake`, `znver3` | Intel Skylake, AMD Zen 3, and processors that have the same instructions |
| `native` | processors like the one of the computer you build on |

If the computer lacks something the program needs, the program stops as soon as it starts, with exit code 102, and says what is missing. For example, a program built with `--cpu v4` on a computer without AVX-512:

```text
this program needs an x86-64-v4 processor (missing: avx512f, avx512bw, avx512cd, avx512dq, avx512vl); build it with --cpu v1
```

If you do not know where the program will run, leave `--cpu` out. `run`, `bench` and `exec` do not take it: they already use the processor of your computer. [`ir`](#see-the-produced-code) takes it too.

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

## Find where the time goes

`--profile` adds a second report: which kind of work and which functions take the time. Take this program:

```saqut title="work.sqt"
int countLetters(text : string) {
    let found = 0;
    for (const c : string in text) {
        if (c == "a") {
            found += 1;
        }
    }
    return found;
}

int main() {
    let total = 0;
    for (let i = 0; i < 300000; i += 1) {
        let line : string = "item " + i.toString() + " banana";
        total += countLetters(line);
    }
    print(total);
    return 0;
}
```

```text output
900000
```

```sh
saqut bench work.sqt --profile
```

```text
work.sqt: 10 runs at -O3
  min     157.0 ms
  median  160.1 ms
  max     183.2 ms

  compile 77.7 ms

  where the time goes
    release              44%
    allocation           31%
    string compare        8%
    string concat         2%
    conversions (as)      2%
    your code            13%

  functions, of your code
    countLetters         85%   work.sqt:1
    main                 15%   work.sqt:11
```

Your numbers will differ.

- `compile` is the time to compile the program before it can run.
- **where the time goes** splits the processor time by kind of work. `your code` is the statements you wrote; `allocation` is getting memory and `release` is giving it back; `string compare` and `string concat` are `==` and `+` on texts.
- **functions** lists the functions that take the most time, with the line where each one starts.

Here most of the time goes to making and freeing strings, so making fewer strings is the way to make this program faster.

The percentages are **processor time**. Time spent waiting, in `sleep`, on a channel or on a lock, does not use the processor and is **not shown**.

From 2.0.1, `saqut bench` can be told how often to run your program. `saqut bench` runs your program ten times. With `--profile` it then runs it up to ten times more, with the measuring turned on. Whatever the program does (writing a file, using the network) happens every time, so you can say how many times it may run:

```sh
saqut bench app.sqt --runs 1
saqut bench app.sqt --profile --runs 1000
```

With `--runs n` the program runs exactly `n` times in all, from 1 to 100000. With `--profile`, some of the runs are timed (half of them, at most ten) and the others are sampled; a single run is both at once. The report says how many times the program ran and how many samples came from it.

When the start and the exit of the program take part of the time, that share has a line of its own, `program start and exit`, and the other percentages are of the rest. The list of functions is of your code: the time that lies in one of your functions, with what it asked of the runtime.

A program that hardly uses the processor, one that only waits for example, gives the measurement little to work with. With fewer than 30 samples no percentage is given:

```text
  4 samples from 10 runs
  too few samples (4) to say where the time goes: the program uses very little CPU time
  more runs give more samples: `--runs 1000` (the program runs 1000 times), or `saqut lab <file.sqt>` (one run, every call counted)
```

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
saqut exec 'for (let i = 0; i < 5; i += 1) { yield i * i; }'
```

```text
[0, 1, 4, 9, 16]
```

An array written in brackets is printed too:

```sh
saqut exec '[1, 2]'
```

```text
[1, 2]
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

## What the compiler optimized

`ir --why` does not print the code. It tells, line by line, what was made faster and what could not be. A `+` line is something done, a `-` line is something not done. Take this program:

```saqut title="why.sqt"
void addInto(target : int[], source : int[]) {
    for (let i = 0; i < target.length; i += 1) {
        target[i] += source[i];
    }
}

int main() {
    let a : int[] = [1, 2, 3, 4];
    let b : int[] = [10, 20, 30, 40];
    addInto(a, b);
    print(a.toString());
    return 0;
}
```

```text output
[11, 22, 33, 44]
```

```sh
saqut ir why.sqt --why
```

```text
why.sqt
    2 | for (let i = 0; i < target.length; i += 1) {
        + moved out of the loop: work that is the same in every round
        - a value is read again in every round: the loop may change it
        + vectorized: 8 values at a time
    3 | target[i] += source[i];
        + moved out of the loop: work that is the same in every round
        - a value is read again in every round: it is only read under a condition
        - a value is read again in every round: the loop may change it
   10 | addInto(a, b);
        - not inlined: 'addInto' is too big (LLVM's cost 430, limit 325)
   11 | print(a.toString());
        + inlined: 'toString<int>' is copied here instead of being called
```

One word needs care. **Vectorized** means the loop handles several elements in one step. A loop marked this way can still go one element at a time while the program runs: that happens when the arrays it works on overlap in memory, which the program checks before the loop starts.

`--why` belongs to `ir` and does not go with `--asm` or `--debug`.

## Function names for perf

`perf` is a Linux tool that measures where a running program spends its processor time. It is installed separately. By itself it cannot name the functions of your program, because their machine code is made while `saqut` runs. `--perf` writes those names where `perf` looks for them, in `/tmp/perf-<number>.map`. With the `work.sqt` program from above:

```sh
perf record saqut run work.sqt --perf
perf report --stdio --sort symbol
```

The first lines of the report look like this; the rest is left out:

```text
     9.12%  [.] countLetters
     7.35%  [.] rt_string_eq
     5.51%  [.] rt_string_slice
     4.94%  [.] rt_release_dead
     4.27%  [.] saqut::rt::heapAllocSlow(saqut::rt::Heap*, unsigned long, saqut::rt::BlockKind)
     4.20%  [.] main
     3.08%  [.] rt_new
     2.67%  [.] rt_string_loop_entry
```

`countLetters` and `main` are your functions; names that start with `rt_` or `saqut::` belong to saQut itself. Your numbers will differ. `--perf` belongs to `run`.

## Where the compile time goes

`build --trace` makes the executable as usual and then prints how long each step of compiling took, and which parts of the optimization and which functions took longest:

```sh
saqut build app.sqt -o app --trace
```

```text
compile time 75.8 ms; percentages are of this

stages
  read and parse                                  3.9 ms   5.2%  █
  type check                                      1.2 ms   1.6%
  HeavyIR, LightIR                                0.5 ms   0.6%
  to LLVM IR                                      1.7 ms   2.2%
  LLVM optimize                                   9.7 ms  12.8%  ██
  machine code                                    8.5 ms  11.2%  ██
  link                                           49.2 ms  64.9%  █████████
  other                                           1.1 ms   1.5%

slowest LLVM passes (optimization only)
  simplifycfg                                     2.8 ms   3.6%  █
  instcombine                                     0.9 ms   1.2%
  inline                                          0.5 ms   0.6%
  indvars                                         0.3 ms   0.4%
  early-cse                                       0.3 ms   0.4%
  loop-unroll-full                                0.3 ms   0.4%
  sroa                                            0.3 ms   0.4%
  ipsccp                                          0.3 ms   0.4%

slowest functions (LLVM optimization only, not machine code)
  square                   app.sqt:1              3.8 ms   5.0%  █
  main                     app.sqt:5              3.4 ms   4.5%  █
  saqut.entry              compiler               0.4 ms   0.5%
  saqut_entry              compiler               0.4 ms   0.5%
  main                     compiler               0.3 ms   0.4%
```

The times differ from run to run and from computer to computer. `--trace` belongs to `build`.

## Flags

| Flag | What it does |
|---|---|
| `-o <output>` | name of the executable (`build`) |
| `-O0`, `-O1`, `-O2`, `-O3` | how much to optimize; `-O3` is the default |
| `--fn <name>` | only this function (`ir`) |
| `--asm` | processor instructions (`ir`) |
| `--profile` | where the time goes (`bench`) |
| `--runs <n>` | how many times the program runs, 1 to 100000 (`bench`, new in 2.0.1) |
| `--check` | only list the files that are not tidy (`fmt`, new in 2.0.1) |
| `--live <path>` | keep a JSON file up to date while the program runs (`lab`, new in 2.0.1); see [Watch it while it runs](/lab/#watch-it-while-it-runs) |
| `--why` | what was optimized and what was not (`ir`) |
| `--perf` | function names for Linux `perf` (`run`) |
| `--trace` | where the compile time went (`build`) |
| `--cpu <name>` | processor to make code for (`build`, `ir`) |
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
| `102` | a built program needs a [newer processor](#choosing-the-processor) |
