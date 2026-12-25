---
title: "Classes and Interfaces"
description: "A class keeps data together with the functions that work on it."
---

A **class** keeps data together with the functions that work on it. Those functions are called **methods**. A value made from a class is an **object**.

```saqut title="first.sqt"
class Counter {
    private value : int = 0;

    public void add() {
        this.value += 1;
    }

    public int get() {
        return this.value;
    }
}

int main() {
    let c = new Counter();
    c.add();
    c.add();
    print(c.get());
    return 0;
}
```

```text output
2
```

## Line by line

- `private value : int = 0;` is a field only the class itself can use. `0` is its starting value.
- `public` members can be used from outside.
- `this` is the object the method was called on; a field is always written `this.value`.
- `new Counter()` makes an object. The line already names the class, so `let c = new Counter();` needs no `: Counter`. Write the type when it differs, as in `let a : Animal = new Dog("Rex");` below.

## Constructor

A **constructor** has the class's name and no result type. It runs on `new` and has to give every field a value.

```saqut title="ctor.sqt"
class Account {
    public owner : string;
    private balance : int;

    Account(owner : string, balance : int) {
        this.owner = owner;
        this.balance = balance;
    }

    public bool withdraw(amount : int) {
        if (amount > this.balance) {
            return false;
        }
        this.balance -= amount;
        return true;
    }

    public int left() {
        return this.balance;
    }
}

int main() {
    let a = new Account("Ada", 100);
    print(a.withdraw(30).toString());
    print(a.withdraw(500).toString());
    print(a.left());
    return 0;
}
```

```text output
true
false
70
```

## Inheritance

`extends` makes a class that has everything of another and may add to it. `super(...)` calls the parent's constructor. A method can be replaced only if the parent marks it `virtual` and the child marks it `override`. `protected` members are visible to child classes. A class extends one class.

```saqut title="inherit.sqt"
class Animal {
    protected name : string;

    Animal(name : string) {
        this.name = name;
    }

    public virtual string sound() {
        return "...";
    }

    public string speak() {
        return this.name + " says " + this.sound();
    }
}

class Dog extends Animal {
    Dog(name : string) {
        super(name);
    }

    public override string sound() {
        return "woof";
    }
}

int main() {
    let a : Animal = new Dog("Rex");
    print(a.speak());
    return 0;
}
```

```text output
Rex says woof
```

## Interfaces

An **interface** lists methods without bodies. A class that `implements` it promises to have them, so different classes can be used in the same way:

```saqut title="interface.sqt"
interface Shape {
    double area();
}

class Square implements Shape {
    private side : double;

    Square(side : double) {
        this.side = side;
    }

    public double area() {
        return this.side * this.side;
    }
}

class Circle implements Shape {
    private radius : double;

    Circle(radius : double) {
        this.radius = radius;
    }

    public double area() {
        return 3.14 * this.radius * this.radius;
    }
}

int main() {
    let shapes : Shape[] = [new Square(2.0), new Circle(1.0)];
    for (const s : Shape in shapes) {
        print(s.area().toString());
    }
    return 0;
}
```

```text output
4
3.14
```

## Walking your own class with for..in

A class can be used in [`for..in`](/for-in/) if it has a public method `iterator()`. It returns a *walker*: an object with `bool next()`, which moves to the next item and says whether there is one, and `value()`, which gives it.

```saqut title="iterplain.sqt"
class NamesIterator {
    private names : string[];
    private at : int = -1;

    NamesIterator(names_ : string[]) {
        this.names = names_;
    }

    public bool next() {
        this.at += 1;
        return this.at < this.names.length;
    }

    public string value() {
        return this.names[this.at];
    }
}

class Team {
    private names : string[] = [];

    public void join(name : string) {
        this.names.push(name);
    }

    public NamesIterator iterator() {
        return new NamesIterator(this.names);
    }
}

int main() {
    let team = new Team();
    team.join("Ada");
    team.join("Alan");
    for (const name : string in team) {
        print(name);
    }
    return 0;
}
```

```text output
Ada
Alan
```

If the walker also has `key()`, each round gives two things, and the loop needs two names:

```saqut title="iterclass.sqt"
class NamesIterator {
    private names : string[];
    private at : int = -1;

    NamesIterator(names_ : string[]) {
        this.names = names_;
    }

    public bool next() {
        this.at += 1;
        return this.at < this.names.length;
    }

    public string value() {
        return this.names[this.at];
    }

    public int key() {
        return this.at;
    }
}

class Team {
    private names : string[] = [];

    public void join(name : string) {
        this.names.push(name);
    }

    public NamesIterator iterator() {
        return new NamesIterator(this.names);
    }
}

int main() {
    let team = new Team();
    team.join("Ada");
    team.join("Alan");
    for (const number : int, name : string in team) {
        print(number.toString() + " " + name);
    }
    return 0;
}
```

```text output
0 Ada
1 Alan
```

With one name it does not compile:

```saqut title="iteronevar.sqt"
class NamesIterator {
    private names : string[];
    private at : int = -1;

    NamesIterator(names_ : string[]) {
        this.names = names_;
    }

    public bool next() {
        this.at += 1;
        return this.at < this.names.length;
    }

    public string value() {
        return this.names[this.at];
    }

    public int key() {
        return this.at;
    }
}

class Team {
    private names : string[] = [];

    public void join(name : string) {
        this.names.push(name);
    }

    public NamesIterator iterator() {
        return new NamesIterator(this.names);
    }
}

int main() {
    let team = new Team();
    team.join("Ada");
    team.join("Alan");
    for (const name : string in team) {
        print(name);
    }
    return 0;
}
```

```text error
iteronevar.sqt:39:5: error: `Team` gives a key and a value in each round [TypeMismatch]
  hint: write a name for the key and one for the value, or walk `keys()`
```

## Common mistakes

```saqut title="private.sqt"
class Counter {
    private value : int = 0;
}

int main() {
    let c : Counter = new Counter();
    print(c.value);
    return 0;
}
```

```text error
private.sqt:7:11: error: `value` is private to `Counter` [InvalidOperandType]
```

Forgetting `this.`:

```saqut title="nothis.sqt"
class Counter {
    private value : int = 0;

    public int get() {
        return value;
    }
}

int main() {
    return 0;
}
```

```text error
nothis.sqt:5:16: error: unknown name `value` [UndefinedName]
hint: a field is reached with `this.value`
```

A missing interface method:

```saqut title="missing.sqt"
interface Shape {
    double area();
}

class Square implements Shape {
}

int main() {
    return 0;
}
```

```text error
missing.sqt:5:1: error: `Square` does not implement `Shape.area` [TypeMismatch]
hint: add a public method with the same signature
```

A constructor marked `private` can be used only inside its class, and one marked `protected` also by child classes. saQut has no `static` members yet, so for now no object can be made from a class with a `private` constructor:

```saqut title="settings.sqt"
class Settings {
    private Settings() {
    }
}

int main() {
    let s = new Settings();
    return 0;
}
```

```text error
settings.sqt:7:13: error: the constructor of `Settings` is private [InvalidOperandType]
```

There are no `static` members: a word such as `static` is reserved.

```saqut title="static.sqt"
class Counter {
    static int next() {
        return 1;
    }
}

int main() {
    return 0;
}
```

```text error
static.sqt:2:5: error: `static` is reserved and not supported yet; the construct is skipped [UnsupportedSyntax]
hint: there are no static members: instead of a static method write a function at file level (outside the class), instead of a static field a file-level `let` or `const`
```

Instead of a static method, write a function outside the class; instead of a static field, a `let` or `const` at the top of the file:

```saqut title="nostatic.sqt"
let count = 0;

int next() {
    count += 1;
    return count;
}

int main() {
    print(next());
    print(next());
    return 0;
}
```

```text output
1
2
```

## Printing an object

`print` writes the text that the public `toString()` of a class gives. A class without one cannot be printed.

```saqut title="class_text.sqt"
class Point {
    private x : int;
    private y : int;

    Point(x : int, y : int) {
        this.x = x;
        this.y = y;
    }

    public string toString() {
        return "(" + this.x.toString() + ", " + this.y.toString() + ")";
    }
}

int main() {
    print(new Point(3, 4));
    return 0;
}
```

```text output
(3, 4)
```

## Exercise

Write a lamp that turns on and off each time it is pressed.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
class Lamp {
    private on : bool = false;

    public void press() {
        this.on = !this.on;
    }

    public bool isOn() {
        return this.on;
    }
}

int main() {
    let lamp = new Lamp();
    lamp.press();
    print(lamp.isOn().toString());
    lamp.press();
    print(lamp.isOn().toString());
    return 0;
}
```

```text output
true
false
```

</details>

Next: [generics](/generics/).
