---
title: "Structs"
description: "A struct groups several named values into one."
---

A **struct** groups several named values, its **fields**, into one new type.

```saqut title="first.sqt"
struct Book {
    title : string;
    pages : int;
}

int main() {
    let book : Book = {title = "Dune", pages = 412};
    print(book.title);
    book.pages = 500;
    print(book.pages);
    return 0;
}
```

```text output
Dune
500
```

## Line by line

- `struct Book { ... }` declares the type. Each field has a name and a type.
- `{title = "Dune", pages = 412}` makes a value. Every field is named; the order is free.
- `book.title` reads a field.

## A list of structs

```saqut title="list.sqt"
struct Item {
    name : string;
    price : int;
}

int total(items : Item[]) {
    let sum : int = 0;
    for (const item : Item in items) {
        sum += item.price;
    }
    return sum;
}

int main() {
    let cart : Item[] = [{name = "pen", price = 15}, {name = "notebook", price = 40}];
    print(total(cart));
    return 0;
}
```

```text output
55
```

## Structs are shared

Assigning or passing a struct does not copy it:

```saqut title="shared.sqt"
struct Point {
    x : int;
    y : int;
}

void moveRight(p : Point) {
    p.x += 1;
}

int main() {
    let a : Point = {x = 1, y = 1};
    let b : Point = a;
    moveRight(b);
    print(a.x);
    return 0;
}
```

```text output
2
```

A struct has only fields. For functions that belong to the data, see [classes](/classes/).

## Common mistakes

A missing field (only [`opt`](/optional/) fields may be left out):

```saqut title="missing.sqt"
struct Point {
    x : int;
    y : int;
}

int main() {
    let p : Point = {x = 1};
    return 0;
}
```

```text error
missing.sqt:7:21: error: missing field(s) of `Point`: y [TypeMismatch]
hint: every field that is not an opt must be given
```

Structs cannot be compared with `==`; compare the fields:

```saqut title="eq.sqt"
struct Point {
    x : int;
}

int main() {
    let a : Point = {x = 1};
    let b : Point = {x = 1};
    print((a == b).toString());
    return 0;
}
```

```text error
eq.sqt:8:12: error: operator `==` cannot be applied to Point [InvalidOperandType]
```

## Exercise

Describe a student with a name and a grade, and print both on one line.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
struct Student {
    name : string;
    grade : int;
}

int main() {
    let s : Student = {name = "Ada", grade = 95};
    print(s.name + ": " + s.grade.toString());
    return 0;
}
```

```text output
Ada: 95
```

</details>

Next: [enums](/enums/).
