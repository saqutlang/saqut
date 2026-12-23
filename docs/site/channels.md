---
title: "Channels"
description: "A channel is a queue that threads use to pass values to each other."
---

A **channel** is a queue between threads: one side puts values in, another takes them out. `channel<int>(2)` carries `int` values and has room for 2.

```saqut title="first.sqt"
void produce(numbers : channel<int>) {
    for (let i : int = 1; i <= 3; i += 1) {
        numbers.send(i * 10);
    }
    numbers.close();
}

int main() {
    let numbers : channel<int> = channel<int>(2);
    spawn produce(numbers);
    for (const n : int in numbers) {
        print(n);
    }
    print("closed");
    return 0;
}
```

```text output
10
20
30
closed
```

## Line by line

- `send` puts a value in. If the channel is full, the sender waits.
- `for..in` over a channel receives until the channel is closed and empty.
- `close` says no more values will come.

A channel is not copied when you pass it to a thread: both sides see the same one.

## send, receive, close

`receive` takes one value and waits if there is none. It returns an [`opt<T>`](/optional/): `null` means the channel is closed and empty. `send` returns `false` on a closed channel. `length` is the number of values waiting, `capacity` the room. `length` can change right after you read it.

```saqut title="close.sqt"
int main() {
    let box : channel<int> = channel<int>(4);
    print(box.send(1).toString());
    print(box.length);
    print(box.capacity);
    box.close();
    print(box.send(2).toString());
    print(box.receive() ?? -1);
    print(box.receive() ?? -1);
    return 0;
}
```

```text output
true
1
4
false
1
-1
```

With capacity 0 the sender waits until a receiver takes the value.

## A chain of threads

```saqut title="pipeline.sqt"
void source(out : channel<string>) {
    out.send("apple");
    out.send("pear");
    out.close();
}

void shout(input : channel<string>, out : channel<string>) {
    for (const word : string in input) {
        out.send(word + "!");
    }
    out.close();
}

int main() {
    let a : channel<string> = channel<string>(1);
    let b : channel<string> = channel<string>(1);
    spawn source(a);
    spawn shout(a, b);
    for (const word : string in b) {
        print(word);
    }
    return 0;
}
```

```text output
apple!
pear!
```

## Common mistakes

Waiting for a value that nobody will send. When every thread is waiting, the program stops:

```saqut title="dead.sqt"
int main() {
    let c : channel<int> = channel<int>(1);
    print("waiting");
    let v : opt<int> = c.receive();
    return 0;
}
```

```text panic
fatal: all green threads are asleep (deadlock)
```

The wrong type:

```saqut title="wrong.sqt"
int main() {
    let c : channel<int> = channel<int>(1);
    c.send("one");
    return 0;
}
```

```text error
wrong.sqt:3:12: error: argument 1 of `send`: expected int, found string [TypeMismatch]
```

## Exercise

Start a thread that sends 1 to 5 and closes the channel; add the values in `main`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
void worker(n : int, out : channel<int>) {
    for (let i : int = 1; i <= n; i += 1) {
        out.send(i);
    }
    out.close();
}

int main() {
    let out : channel<int> = channel<int>(8);
    spawn worker(5, out);
    let total : int = 0;
    for (const v : int in out) {
        total += v;
    }
    print(total);
    return 0;
}
```

```text output
15
```

</details>

Next: [onMessage](/on-message/).
