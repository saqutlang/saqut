---
title: "Locks and Atomics"
description: "Use mutex or atomic for data that several threads change."
---

Sometimes several threads really have to change the same data. saQut allows it in two forms only, so that it cannot happen by accident.

## mutex

A **mutex** holds a value that can be reached only inside `lock`. Only one thread at a time is inside; the others wait.

```saqut title="first.sqt"
struct Total {
    value : int;
}

void add(total : mutex<Total>, done : channel<bool>) {
    for (let i = 0; i < 1000; i += 1) {
        lock (total as t) {
            t.value += 1;
        }
    }
    done.send(true);
}

int main() {
    let total : mutex<Total> = mutex<Total>({value = 0});
    let done : channel<bool> = channel<bool>(4);
    for (let i = 0; i < 4; i += 1) {
        spawn add(total, done);
    }
    for (let i = 0; i < 4; i += 1) {
        let ok : bool = done.receive() ?? false;
    }
    lock (total as t) {
        print(t.value);
    }
    return 0;
}
```

```text output
4000
```

- `mutex<Total>({value = 0})` creates it with its first value.
- `lock (total as t) { ... }` locks, gives the value the name `t`, and unlocks at the closing `}`.
- `t` cannot be taken out of the block.

Without the lock the 4000 additions could overwrite one another. With it the result is always 4000. Keep the block short: the other threads wait for it.

If a thread panics inside a `lock` block, the value may be half changed. The mutex is then **poisoned**: every later `lock` on it panics. Do the checks that could panic before the `lock`. See [what stops when](/what-stops-when/#panic-inside-lock).

## atomic

An **atomic** is a single value whose operations cannot be interrupted. It is for counters and flags. It exists for `int`, `long`, `uint`, `bool` and [`decimal`](/decimal/#with-threads).

```saqut title="atomic.sqt"
void visit(counter : atomic<int>, done : channel<bool>) {
    for (let i = 0; i < 1000; i += 1) {
        counter.add(1);
    }
    done.send(true);
}

int main() {
    let counter : atomic<int> = atomic<int>(0);
    let done : channel<bool> = channel<bool>(2);
    spawn visit(counter, done);
    spawn visit(counter, done);
    for (let i = 0; i < 2; i += 1) {
        let ok : bool = done.receive() ?? false;
    }
    print(counter.get());
    return 0;
}
```

```text output
2000
```

Its operations are `get`, `set`, `add`, `sub` and `compareExchange(expected, desired)`, which changes the value only if it equals `expected` and says whether it did. `bool` has no `add` and `sub`. With `decimal`, `add` and `sub` panic on overflow, as ordinary `decimal` arithmetic does.

```saqut title="ops.sqt"
int main() {
    let a : atomic<int> = atomic<int>(10);
    a.add(5);
    a.sub(3);
    print(a.get());
    print(a.compareExchange(12, 100).toString());
    print(a.compareExchange(12, 200).toString());
    a.set(1);
    print(a.get());
    return 0;
}
```

```text output
12
true
false
1
```

## Global variables

A `let` variable outside functions cannot be used by spawned threads. Pass a `mutex` or `atomic` instead:

```saqut title="global.sqt"
let total : int = 0;

void add() {
    total += 1;
}

int main() {
    spawn add();
    return 0;
}
```

```text error
global.sqt:4:5: error: global `total` cannot be used by spawned code; use `atomic` or `mutex` [GlobalFromThread]
hint: only a `const` number, bool, string, `atomic`, `mutex` or `shared<T>` is shared between threads; pass a value or a channel
```

Next: [common thread mistakes](/thread-mistakes/).
