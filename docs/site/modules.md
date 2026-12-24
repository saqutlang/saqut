---
title: "Modules"
description: "Split a program into files and import what you need."
---

A **module** is a file. It lets you split a program and use one file's names in another.

The first file, `shop.sqt`:

```saqut title="shop.sqt" module
export struct Item {
    name : string;
    price : int;
}

export const taxPercent = 20;

export int withTax(price : int) {
    return price + price * taxPercent / 100;
}
```

The second file, in the same folder, is the one you run:

```saqut title="main.sqt"
import { Item, withTax } from "shop.sqt";

int main() {
    let pen : Item = {name = "pen", price = 50};
    print(withTax(pen.price));
    return 0;
}
```

```text output
60
```

## Line by line

- `export` makes a name visible to other files. Without it a name stays private to its file.
- `import` brings names in: `import { Item, withTax } from "shop.sqt";` lists what is taken. The path starts from the importing file's folder.

`export` works on functions, structs, classes, enums, `let` and `const`.

## Renaming

```saqut title="greet.sqt" module
export string greet(name : string) {
    return "Hello, " + name;
}
```

```saqut title="alias.sqt"
import { greet as hello } from "greet.sqt";

int main() {
    print(hello("Ada"));
    return 0;
}
```

```text output
Hello, Ada
```

## Standard modules

Modules that come with saQut are imported by name, without a path. `math` has `abs`, `min`, `max` and `sqrt`:

```saqut title="math.sqt"
import { abs, max, sqrt } from "math";

int main() {
    print(abs(-7));
    print(max(3, 9));
    print(sqrt(2.0).toString());
    return 0;
}
```

```text output
7
9
1.4142135623730951
```

## Common mistakes

Importing a name that is not exported:

```saqut title="secret.sqt" module
int hidden() {
    return 1;
}
```

```saqut title="private.sqt"
import { hidden } from "secret.sqt";

int main() {
    return 0;
}
```

```text error
private.sqt:1:10: error: `hidden` is not exported by secret.sqt [InvalidImport]
hint: mark it with `export` in that file
```

Using a name without importing it. For standard modules the message says which line to add:

```saqut title="nomath.sqt"
int main() {
    print(abs(-7));
    return 0;
}
```

```text error
nomath.sqt:2:11: error: unknown function `abs` [UndefinedFunction]
hint: import it: import { abs } from "math";
```

In the [editor](/editor-setup/) the same hint also covers your own files, and a quick fix writes the line for you.

There is no `import` of everything:

```saqut title="star.sqt"
import * from "shop.sqt";

int main() {
    return 0;
}
```

```text error
star.sqt:1:8: error: imported names are written inside `{ ... }`; there is no nameless or star import, found: `*` [InvalidImport]
hint: `import { name, other as alias } from "file.sqt";`
```

Next: [threads](/threads/).
