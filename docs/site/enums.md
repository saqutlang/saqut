---
title: "Enums"
description: "An enum is a type whose value is one of a fixed set of names."
---

An **enum** is a type whose value is one of the names you list. It replaces "magic" numbers or texts with names the compiler knows.

```saqut title="first.sqt"
enum Color { Red, Green, Blue }

int main() {
    let c : Color = Color.Green;
    switch (c) {
        case Color.Red:
            print("stop");
        case Color.Green:
            print("go");
        case Color.Blue:
            print("look");
    }
    return 0;
}
```

```text output
go
```

## Line by line

`enum Color { Red, Green, Blue }` declares the type. A value is written `Color.Green`. A [`switch`](/switch/) over an enum must handle every value, so adding a value shows you every place to update. Each `case` ends by itself: no `break` is needed.

A comma after the last name is allowed: `enum Color { Red, Green, Blue, }`.

## Numbers behind the names

Each value has a number: the first is 0 and each next one is one more, unless you give it. `as int` reads it. `from` goes the other way and may fail, so it returns a [`Result`](/errors/).

```saqut title="numbers.sqt"
enum Level { Low = 1, Medium, High = 10 }

int main() {
    print(Level.Low as int);
    print(Level.Medium as int);
    print(Level.High as int);

    let known : Level = Level.from(10) ?? Level.Low;
    let unknown : Level = Level.from(7) ?? Level.Low;
    print(known as int);
    print(unknown as int);
    return 0;
}
```

```text output
1
2
10
10
1
```

## Writing an enum value

`toString()` gives the name of a value, and `print` writes it the same way, also inside an array:

```saqut title="enumprint.sqt"
enum Color { Red, Green, Blue }

int main() {
    let c : Color = Color.Green;
    print(c);
    print("color: " + c.toString());
    let all : Color[] = [Color.Red, Color.Blue];
    print(all);
    return 0;
}
```

```text output
Green
color: Green
[Red, Blue]
```

## Common mistakes

```saqut title="missing.sqt"
enum Color { Red, Green, Blue }

int main() {
    let c : Color = Color.Red;
    switch (c) {
        case Color.Red:
            print("red");
    }
    return 0;
}
```

```text error
missing.sqt:5:5: error: the switch does not handle Color.Green, Color.Blue [TypeMismatch]
hint: add the missing case(s) or a `default`
```

An enum is not an `int`:

```saqut title="implicit.sqt"
enum Color { Red, Green }

int main() {
    let n : int = Color.Red;
    return 0;
}
```

```text error
implicit.sqt:4:19: error: cannot initialize int variable `n` with Color [TypeMismatch]
hint: convert explicitly with `as`
```

## Exercise

Make an enum of four directions and a function that returns the opposite one as text.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
enum Direction { North, South, East, West }

string opposite(d : Direction) {
    return switch (d) {
        case Direction.North: yield "South";
        case Direction.South: yield "North";
        case Direction.East: yield "West";
        case Direction.West: yield "East";
    };
}

int main() {
    print(opposite(Direction.East));
    return 0;
}
```

```text output
West
```

</details>

Next: [opt and empty values](/optional/).
