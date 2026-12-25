---
title: "cli"
description: "Read options and arguments from the command line of your program."
---

The words written after a program's name, as in `greet --loud Ada`, are its **command line**. A word that starts with `-` is usually an **option** (`--greeting Hi`) or a **flag**, an option without a value (`--loud`). The other words are **arguments**. The `cli` module reads them for you and writes the help text. It is a module for your own programs; the `saqut` command itself is on the [command line page](/cli/).

You describe what the program takes, then give the words to `parse`. [`args()`](/sys/) gives the words; run your program with `saqut run greet.sqt -- --loud Ada`.

```saqut title="greet.sqt"
import { newCli, Cli, CliResult } from "cli";
import { args } from "sys";

Result<void> run(words : string[]) {
    let cli : Cli = newCli("greet", "Says hello to people.");
    cli.option("greeting", "g", "WORD", "what to say instead of Hello");
    cli.flag("loud", "l", "in capital letters");
    cli.restArguments("names", "who to greet");

    let given : CliResult = cli.parse(words)?;
    if (given.wantsHelp()) {
        print(given.help());
        return;
    }
    let greeting : string = given.option("greeting") ?? "Hello";
    for (const name : string in given.rest()) {
        let line : string = greeting + ", " + name + "!";
        if (given.flag("loud")) {
            line = line.toUpper();
        }
        print(line);
    }
    return;
}

int main() {
    // a real program passes `args()`; the two calls below show what it gets
    run(["--loud", "-g", "Hi", "Ada", "Grace"]) catch e {
        print(e.message);
    };
    run(["--help"]) catch e {
        print(e.message);
    };
    run(args()) catch e {
        print(e.message);
        return 2;
    };
    return 0;
}
```

```text output
HI, ADA!
HI, GRACE!
Usage: greet [options] [names...]

Says hello to people.

Arguments:
  names  who to greet

Options:
  -g, --greeting WORD  what to say instead of Hello
  -l, --loud           in capital letters
  -h, --help           show this help
```

## Line by line

- `newCli(name, description)` starts the description.
- `option(name, short, valueName, help)` takes a value. `short` is one letter or `""`.
- `flag(name, short, help)` has no value.
- `restArguments(name, help)` takes all words that are left.
- `parse(words)` returns a [`Result<CliResult>`](/errors/). It never prints or stops the program.
- `--help` and `-h` only make `wantsHelp()` true; print `help()` and stop.

## Declaring

On a `Cli`:

- `void option(name : string, short : string, valueName : string, help : string)`
- `void flag(name : string, short : string, help : string)`
- `void argument(name : string, help : string)`<br />a positional argument that must be given
- `void optionalArgument(name : string, help : string)`<br />one that may be left out
- `void restArguments(name : string, help : string)`<br />all that are left, none or more
- `Cli command(name : string, description : string)`<br />a subcommand, as in `git commit`
- `Result<CliResult> parse(words : string[])`
- `string help()`

The function `Cli newCli(name : string, description : string)` makes a `Cli`.

## Reading the result

On a `CliResult`, ask by the long name:

- `opt<string> option(name)`: the value, the last one if given several times
- `string[] values(name)`: every value
- `bool flag(name)`: was it given
- `int count(name)`: how many times
- `opt<string> argument(name)`, `bool has(name)`: a positional argument
- `string[] rest()`: the words of `restArguments`
- `opt<string> command()`: the subcommand named, `null` if none
- `bool wantsHelp()`, `string help()`

## How words may be written

`--name value`, `--name=value`, `-n value` and `-nvalue` mean the same. Short flags can be joined: `-vv`. After `--` every word is an argument.

```saqut title="spelling.sqt"
import { newCli, Cli, CliResult } from "cli";

Cli declare() {
    let cli : Cli = newCli("pack", "Packs files.");
    cli.option("output", "o", "FILE", "where to write");
    cli.option("exclude", "x", "PATTERN", "skip these files");
    cli.flag("verbose", "v", "say more; -vv says even more");
    cli.argument("source", "the folder to pack");
    cli.optionalArgument("label", "a name for the archive");
    return cli;
}

Result<void> show(words : string[]) {
    let given : CliResult = declare().parse(words)?;
    print("output   " + (given.option("output") ?? "-"));
    print("exclude  [" + given.values("exclude").join(" ") + "]");
    print("verbose  " + given.count("verbose").toString());
    print("source   " + (given.argument("source") ?? "-"));
    print("label    " + given.has("label").toString());
    return;
}

int main() {
    let lines : string[] = [
        "-vv --output=a.zip -x *.o -x*.log photos",
        "-oa.zip -- -strange-name summer"
    ];
    for (const line : string in lines) {
        print("> " + line);
        show(line.words()) catch e {
            print(e.message);
        };
    }
    return 0;
}
```

```text output
> -vv --output=a.zip -x *.o -x*.log photos
output   a.zip
exclude  [*.o *.log]
verbose  2
source   photos
label    false
> -oa.zip -- -strange-name summer
output   a.zip
exclude  []
verbose  0
source   -strange-name
label    true
```

## Subcommands

`command` returns a new `Cli` with its own options and arguments. The command must be the first word that is not an option. Options of the outer command go before its name, those of the subcommand after it. For a command inside a command, `command()` gives both names, such as `remote add`.

```saqut title="commands.sqt"
import { newCli, Cli, CliResult } from "cli";

Cli declare() {
    let cli : Cli = newCli("notes", "Keeps short notes.");
    cli.flag("quiet", "q", "print less");
    let add : Cli = cli.command("add", "write a note");
    add.argument("text", "the note");
    add.option("tag", "t", "NAME", "label it");
    cli.command("list", "show all notes");
    return cli;
}

Result<void> run(words : string[]) {
    let given : CliResult = declare().parse(words)?;
    if (given.wantsHelp()) {
        print(given.help());
        return;
    }
    let chosen : string = given.command() ?? "(none)";
    print("command: " + chosen);
    if (chosen == "add") {
        print("text: " + (given.argument("text") ?? "")
              + ", tag: " + (given.option("tag") ?? "-"));
    }
    return;
}

int main() {
    let lines : string[] = ["-q add milk --tag shop", "list", "add --help", ""];
    for (const line : string in lines) {
        print("> " + line);
        run(line.words()) catch e {
            print(e.message);
        };
    }
    print(declare().help());
    return 0;
}
```

```text output
> -q add milk --tag shop
command: add
text: milk, tag: shop
> list
command: list
> add --help
Usage: notes add [options] <text>

write a note

Arguments:
  text  the note

Options:
  -t, --tag NAME  label it
  -h, --help      show this help
> 
command: (none)
Usage: notes [options] <command>

Keeps short notes.

Options:
  -q, --quiet  print less
  -h, --help   show this help

Commands:
  add   write a note
  list  show all notes
```

## Errors the user makes

`parse` names the word that is wrong, and suggests a close one.

```saqut title="clierrors.sqt"
import { newCli, Cli, CliResult } from "cli";

int main() {
    let cli : Cli = newCli("pack", "Packs files.");
    cli.option("output", "o", "FILE", "where to write");
    cli.flag("verbose", "v", "say more");
    cli.argument("source", "the folder to pack");

    let lines : string[] = ["--verbos src", "--output", "--verbose=yes src", "-z src", "",
                            "a b"];
    for (const line : string in lines) {
        let given : CliResult = cli.parse(line.words()) catch e {
            print(e.message);
            continue;
        };
        print("ok");
    }
    return 0;
}
```

```text output
unknown option --verbos, did you mean --verbose?
option --output needs a value
option --verbose takes no value
unknown option -z
missing argument <source>
unexpected argument 'b'
```

## Common mistakes

Asking about a name you never declared is a mistake in the program, so it panics and does not answer "not given":

```saqut title="undeclared.sqt"
import { newCli, Cli, CliResult } from "cli";

int main() {
    let cli : Cli = newCli("pack", "Packs files.");
    cli.flag("verbose", "v", "say more");
    let given : CliResult = cli.parse([]) catch e {
        print(e.message);
        return 1;
    };
    print(given.flag("verbos"));
    return 0;
}
```

```text panic
panic: the name is not defined on this Cli at undeclared.sqt:10:11
```

A mistake in the declaration itself is reported by `parse` as an error:

```saqut title="declaration.sqt" exit=1
import { newCli, Cli, CliResult } from "cli";

int main() {
    let cli : Cli = newCli("pack", "Packs files.");
    cli.optionalArgument("target", "where to");
    cli.argument("source", "what to pack");
    let given : CliResult = cli.parse(["a"]) catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
command line declaration of pack: required argument source comes after an optional one
```

## Exercise

Write a program `add` with a flag `--verbose` and two arguments `a` and `b`, and print their sum. Try it with the words `-v 3 4`.

<details>
<summary>Answer</summary>

```saqut title="addcli.sqt"
import { newCli, Cli, CliResult } from "cli";

Result<void> run(words : string[]) {
    let cli : Cli = newCli("add", "Adds two numbers.");
    cli.flag("verbose", "v", "show the numbers");
    cli.argument("a", "first number");
    cli.argument("b", "second number");

    let given : CliResult = cli.parse(words)?;
    let a : int = int.parse(given.argument("a") ?? "")?;
    let b : int = int.parse(given.argument("b") ?? "")?;
    if (given.flag("verbose")) {
        print(a.toString() + " + " + b.toString());
    }
    print(a + b);
    return;
}

int main() {
    run(["-v", "3", "4"]) catch e {
        print(e.message);
        return 1;
    };
    return 0;
}
```

```text output
3 + 4
7
```

</details>

Next: [log](/log/).
