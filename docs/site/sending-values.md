---
title: "Sending Values"
description: "Sending a value hands it over; write copy or share to keep using it."
---

Two threads changing the same data at once produces wrong results. saQut prevents it with one rule: **every value has one owner**. Sending hands the value to the receiver.

```saqut title="first.sqt"
void show(lists : channel<int[]>, done : channel<bool>) {
    let list : int[] = lists.receive() ?? [];
    print("received " + list.toString());
    done.send(true);
}

int main() {
    let lists : channel<int[]> = channel<int[]>(1);
    let done : channel<bool> = channel<bool>(1);
    let numbers : int[] = [1, 2, 3];
    lists.send(numbers);
    spawn show(lists, done);
    let ok : bool = done.receive() ?? false;
    return 0;
}
```

```text output
received [1, 2, 3]
```

After `lists.send(numbers)` the name `numbers` can no longer be used. This is a **move**. No copy is made.

## The three ways to send

| Written | Meaning | Afterwards you |
|---|---|---|
| `send(x)` or `send(move x)` | hand it over | cannot use `x` |
| `send(copy x)` | send a separate copy | keep and change `x` |
| `send(share x)` | make it read only, both read it | read `x`, never change it |

The same rules apply to the arguments of `spawn`. Numbers and `bool` are always copied.

### copy

```saqut title="copy.sqt"
int main() {
    let lists : channel<int[]> = channel<int[]>(1);
    let numbers : int[] = [1, 2, 3];
    lists.send(copy numbers);
    numbers[0] = 100;

    let got : int[] = lists.receive() ?? [];
    print(numbers.toString());
    print(got.toString());
    return 0;
}
```

```text output
[100, 2, 3]
[1, 2, 3]
```

### share

The receiving channel has the type `channel<shared<T>>`. A shared value is frozen: nobody can write to it.

```saqut title="share.sqt"
struct Settings {
    limit : int;
}

void reader(c : channel<shared<Settings>>, done : channel<bool>) {
    for (const s : shared<Settings> in c) {
        print(s.limit);
    }
    done.send(true);
}

int main() {
    let c : channel<shared<Settings>> = channel<shared<Settings>>(1);
    let done : channel<bool> = channel<bool>(1);
    let settings : Settings = {limit = 5};
    c.send(share settings);
    c.close();
    spawn reader(c, done);
    let ok : bool = done.receive() ?? false;
    print(settings.limit);
    return 0;
}
```

```text output
5
5
```

## Open files and connections

An open file or connection has an owner too: the thread that opened it. When you move it with `spawn` or `send`, the receiving thread becomes the owner; with `copy` the owner stays the same. This matters when a thread panics: only what it owns is closed. See [what stops when](/what-stops-when/#who-owns-it).

## Common mistakes

Using a value after it was moved:

```saqut title="moved.sqt"
int main() {
    let lists : channel<int[]> = channel<int[]>(1);
    let numbers : int[] = [1, 2, 3];
    lists.send(numbers);
    print(numbers.length);
    return 0;
}
```

```text error
moved.sqt:5:11: error: `numbers` is used after it was moved by `send` [UseAfterMove]
hint: write `copy` at the send to keep the value
```

Sending a parameter: the function does not own it, the caller does. Write `copy job`:

```saqut title="borrowed.sqt"
struct Job {
    name : string;
}

void forward(job : Job, out : channel<Job>) {
    out.send(job);
}

int main() {
    return 0;
}
```

```text error
borrowed.sqt:6:14: error: `job` is borrowed; write `copy job` [SendNotOwned]
```

Writing after `share`:

```saqut title="written.sqt"
struct Settings {
    limit : int;
}

int main() {
    let c : channel<shared<Settings>> = channel<shared<Settings>>(1);
    let s : Settings = {limit = 5};
    c.send(share s);
    s.limit = 6;
    return 0;
}
```

```text error
written.sqt:9:5: error: `s` is written after `share` [WriteAfterShare]
hint: `copy` it before sharing to keep a writable value
```

Class objects cannot cross threads at all:

```saqut title="klass.sqt"
class Counter {
    public value : int = 0;
}

int main() {
    let c : channel<Counter> = channel<Counter>(1);
    return 0;
}
```

```text error
klass.sqt:6:13: error: class `Counter` cannot be a channel type [NotSendable]
hint: only plain data crosses a thread boundary
klass.sqt:6:32: error: class `Counter` cannot be a channel type [NotSendable]
hint: only plain data crosses a thread boundary
```

Next: [locks and atomics](/locks/).
