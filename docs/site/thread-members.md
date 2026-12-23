---
title: "channel, mutex, atomic"
description: "Every member of the types that threads share."
---

These three types connect [threads](/threads/). They are part of the language: nothing is imported. `T` stands for the type of the value they hold.

## channel

[Channels](/channels/) introduces them. `channel<int>(4)` makes a channel with room for 4 values.

| Signature | What it does |
|---|---|
| `bool send(value : T)` | puts a value in, waits while the channel is full; `false` if it is closed |
| `opt<T> receive()` | takes a value out, waits while there is none; `null` if it is closed and empty |
| `void close()` | no more values will come; what is inside can still be received |
| `void onMessage(callback : void(T))` | calls the function for every value; see [onMessage](/on-message/) |
| `length : int` | number of values waiting |
| `capacity : int` | the room given when the channel was made |

`for..in` over a channel receives until it is closed and empty.

```saqut title="channel.sqt"
void sender(numbers : channel<int>) {
    numbers.send(7);
    numbers.close();
}

int main() {
    let numbers : channel<int> = channel<int>(4);
    print(numbers.send(1).toString());
    numbers.send(2);
    print(numbers.length);
    print(numbers.capacity);
    print(numbers.receive() ?? -1);
    spawn sender(numbers);
    for (const n : int in numbers) {
        print(n);
    }
    print(numbers.send(8).toString());
    return 0;
}
```

```text output
true
2
4
1
2
7
false
```

## mutex

[Locks and atomics](/locks/) introduces it. `mutex<Total>({value = 0})` makes one around a value.

| Form | What it does |
|---|---|
| `lock (m as name) { ... }` | waits until no other thread is inside, gives the value a name for the block, unlocks at the closing brace |

The value can be reached in no other way. If a thread stops with a panic inside the block, the next `lock` on that mutex panics too.

```saqut title="mutex.sqt"
struct Total {
    value : int;
}

int main() {
    let total : mutex<Total> = mutex<Total>({value = 1});
    lock (total as t) {
        t.value += 4;
    }
    lock (total as t) {
        print(t.value);
    }
    return 0;
}
```

```text output
5
```

## atomic

`atomic<int>(0)` makes one with its first value. It exists for `int`, `long`, `uint` and `bool`.

| Signature | What it does |
|---|---|
| `T get()` | the value now |
| `void set(next : T)` | replaces the value |
| `void add(amount : T)` | adds; not for `bool` |
| `void sub(amount : T)` | subtracts; not for `bool` |
| `bool compareExchange(expected : T, desired : T)` | changes the value to `desired` only if it equals `expected`; says whether it did |

```saqut title="atomic.sqt"
int main() {
    let visits : atomic<int> = atomic<int>(10);
    visits.add(5);
    visits.sub(3);
    print(visits.get());
    print(visits.compareExchange(12, 100).toString());
    print(visits.compareExchange(12, 200).toString());
    visits.set(1);
    print(visits.get());
    let ready : atomic<bool> = atomic<bool>(false);
    ready.set(true);
    print(ready.get().toString());
    return 0;
}
```

```text output
12
true
false
1
true
```
