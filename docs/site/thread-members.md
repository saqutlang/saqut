---
title: "channel, mutex, atomic"
description: "Every member of the types that threads share."
tableOfContents:
  maxHeadingLevel: 4
---

These three types connect [threads](/threads/). They are part of the language: nothing is imported. `T` stands for the type of the value they hold.

## Reference

`channel`, `mutex` and `atomic` are part of the language: nothing is imported.

### Channel

```saqut signature
channel<T>(capacity : int)
```

A queue between threads; `channel<int>(4)` has room for 4 values, `channel<int>(0)` none, so sender and receiver meet. [Channels](/channels/) introduces it.

Two read only members: `length : int`, the number of values waiting (it may change right after you read it), and `capacity : int`. `for..in` over a channel receives until it is closed and empty.

**Parameters**

- **capacity** (`int`): how many values fit

**Errors**: Panics if `capacity` is negative.

#### Channel.send

```saqut signature
bool send(value : T)
```

Puts a value in; waits while the channel is full.

**Parameters**

- **value** (`T`): the value to send

**Returns**: `false` if the channel is closed.

#### Channel.receive

```saqut signature
opt<T> receive()
```

Takes a value out; waits while there is none.

**Returns**: The value, or `null` when the channel is closed and empty.

#### Channel.onMessage

```saqut signature
void onMessage(callback : void(T))
```

Registers a function that runs for every value; see [onMessage](/on-message/).

**Parameters**

- **callback** (`void(T)`): your function

#### Channel.close

```saqut signature
void close()
```

Says that no more values will come. What is inside can still be received.

### Mutex

```saqut signature
mutex<T>(value : T)
```

A value that one thread at a time may use. [Locks and atomics](/locks/) introduces it. Use it with `lock (m as name) { ... }`: it waits for the others, names the value for the block and unlocks at the closing brace.

The value can be reached only through `lock`.

**Parameters**

- **value** (`T`): the first value

**Errors**: If a thread stops with a panic inside the block, the next `lock` on that mutex panics too.

### Atomic

```saqut signature
atomic<T>(value : T)
```

One value that threads change safely without a lock. It exists for `int`, `long`, `uint`, `bool` and `decimal`.

**Parameters**

- **value** (`T`): the first value

#### Atomic.get

```saqut signature
T get()
```

Gives the value now.

#### Atomic.set

```saqut signature
void set(next : T)
```

Replaces the value.

**Parameters**

- **next** (`T`): the new value

#### Atomic.compareExchange

```saqut signature
bool compareExchange(
    expected : T,
    desired : T
)
```

Changes the value to `desired` only if it equals `expected`.

**Parameters**

- **expected** (`T`): the value you think it has
- **desired** (`T`): the new value

**Returns**: Whether it changed.

#### Atomic.add

```saqut signature
void add(amount : T)
```

Adds to the value. Not for `bool`.

**Parameters**

- **amount** (`T`): what to add

**Errors**: On overflow, `decimal` always panics; `int`, `long` and `uint` panic with `--debug` and wrap around otherwise.

#### Atomic.sub

```saqut signature
void sub(amount : T)
```

Subtracts from the value. Not for `bool`.

**Parameters**

- **amount** (`T`): what to subtract

**Errors**: On overflow, `decimal` always panics; `int`, `long` and `uint` panic with `--debug` and wrap around otherwise.

## Examples

### A channel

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

### A mutex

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

### An atomic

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
