---
title: "Tutorial: a to-do list"
description: "Build a small program that keeps a to-do list in a file: add, list and remove."
---

In this tutorial you write a program that remembers your tasks. They are kept in a file, so they are still there when you run it again. You will use [files](/fs/), [`utf8`](/encoding/), [standard input](/standard-streams/), [arrays](/arrays/) and [errors](/errors/).

## Step 1: write a file and read it back

A file holds bytes. `encode` turns text into bytes, and `decode` turns bytes back into text. Both reading and writing can fail, so they are inside a function that returns `Result<void>`, and each call ends with `?`.

```saqut title="step1.sqt"
import { writeFile, readFile } from "fs";
import { encode, decode } from "utf8";

Result<void> work() {
    writeFile("todo.txt", encode("buy milk\ncall the school\n"))?;
    print(decode(readFile("todo.txt")?)?);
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
buy milk
call the school

```

Each task is on its own line: `\n` is the end of a line.

## Step 2: turn the file into a list

In the program a list of tasks is a `string[]`. `load` reads the file and splits it into lines; when there is no file yet, the list is empty. `save` puts the lines together again and writes the file.

```saqut title="step2.sqt"
import { writeFile, readFile, existsFile } from "fs";
import { encode, decode } from "utf8";

Result<string[]> load(path : string) {
    let tasks : string[] = [];
    if (!existsFile(path)) {
        return tasks;
    }
    let text : string = decode(readFile(path)?)?;
    for (const line : string in text.split("\n")) {
        if (line != "") {
            tasks.push(line);
        }
    }
    return tasks;
}

Result<void> save(path : string, tasks : string[]) {
    let text : string = "";
    for (const task : string in tasks) {
        text = text + task + "\n";
    }
    writeFile(path, encode(text))?;
    return;
}

Result<void> work() {
    let tasks : string[] = load("todo.txt")?;
    tasks.push("buy milk");
    save("todo.txt", tasks)?;
    print(load("todo.txt")?.length);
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
1
```

If you run this program a second time, it prints `2`: the first task is still in the file.

## Step 3: commands

Now the program reads one command per line: `add <task>`, `list` or `remove <number>`. `readLine` gives `null` when the input ends, and the loop stops there. Run it, type the commands, and finish with Ctrl+D. The example below starts without a `todo.txt` file.

```saqut title="todo.sqt"
import { writeFile, readFile, existsFile } from "fs";
import { readLine } from "stdin";
import { encode, decode } from "utf8";

Result<string[]> load(path : string) {
    let tasks : string[] = [];
    if (!existsFile(path)) {
        return tasks;
    }
    let text : string = decode(readFile(path)?)?;
    for (const line : string in text.split("\n")) {
        if (line != "") {
            tasks.push(line);
        }
    }
    return tasks;
}

Result<void> save(path : string, tasks : string[]) {
    let text : string = "";
    for (const task : string in tasks) {
        text = text + task + "\n";
    }
    writeFile(path, encode(text))?;
    return;
}

void show(tasks : string[]) {
    if (tasks.isEmpty()) {
        print("nothing to do");
    }
    for (let i : int = 0; i < tasks.length; i += 1) {
        print((i + 1).toString() + ". " + tasks[i]);
    }
}

Result<void> run(path : string) {
    let tasks : string[] = load(path)?;
    while (true) {
        const line : string = readLine()? else { break; };
        if (line.startsWith("add ")) {
            tasks.push(line.slice(4, line.length).trim());
            save(path, tasks)?;
        } else if (line == "list") {
            show(tasks);
        } else if (line.startsWith("remove ")) {
            let number : int = int.parse(line.slice(7, line.length)) ?? 0;
            if (number >= 1 && number <= tasks.length) {
                print("removed: " + tasks.removeAt(number - 1));
                save(path, tasks)?;
            } else {
                print("no such task");
            }
        } else {
            print("commands: add <task>, list, remove <number>");
        }
    }
    return;
}

int main() {
    run("todo.txt") catch e {
        print(e.message);
    };
    return 0;
}
```

```text input
add buy milk
add call the school
list
remove 1
remove 9
list
hello
```

```text output
1. buy milk
2. call the school
removed: buy milk
no such task
1. call the school
commands: add <task>, list, remove <number>
```

`slice(4, line.length)` cuts off the word `add` and the space. `int.parse(...) ?? 0` turns a wrong number into 0, which is not a task number, so the program says so instead of stopping.

## Common mistake

Removing without checking the number. `tasks.removeAt(8)` on a list of two tasks stops the program with a [panic](/errors/#panic). Check the range first, as the program does.

## Exercise

Add a command `clear` that removes all tasks.

<details>
<summary>Answer</summary>

Add this branch before the last `else`:

```saqut fragment
} else if (line == "clear") {
    tasks.clear();
    save(path, tasks)?;
```

</details>
