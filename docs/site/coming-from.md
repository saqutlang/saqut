---
title: "Coming from Another Language"
description: "What replaces try/catch, async/await, thread pools, shared lists and the ternary operator in saQut."
---

Variables, `if`, loops, functions and classes work much as you know them from Java, C#, JavaScript or Go. Four things are different. This page shows each one next to code you know.

One more difference shows up in the first minute: the type may be left out only when the value is a literal such as `0`, `"a"` or `true`, or `new T(...)`. Everywhere else you write it: `let half : int = 7 / 2;`, `let out : channel<string> = channel<string>(4);`.

| You write | In saQut |
|---|---|
| `try` / `catch` / `throw` | [`Result<T>`](/errors/), `?` and `catch` |
| `async` / `await`, a thread pool | [`spawn`](/spawn/) |
| a shared list and a lock | [a channel](/channels/) |
| `a ? b : c` | an [`if` that gives a value](/yield/) |
| `null` in any variable | only in [`opt<T>`](/optional/) |
| `try` / `finally` | [`defer`](/errors/#cleaning-up-defer) (new in 2.0.1) |
| `static` methods and `static final` | `static` methods and `static const` (new in 2.0.1) |

## try/catch becomes Result

In Java:

```java
int half(int n) {
    if (n % 2 != 0) throw new IllegalArgumentException("the number is odd");
    return n / 2;
}

try {
    int q = half(half(6));
} catch (IllegalArgumentException e) {
    System.out.println("failed: " + e.getMessage());
}
```

Nothing in the line `half(half(6))` tells you that it can fail. In saQut the type says so, and the place where a failure leaves the function is marked with `?`:

```saqut title="result.sqt" exit=1
Result<int> half(n : int) {
    if (n % 2 != 0) {
        return Error("the number is odd");
    }
    return n / 2;
}

Result<int> quarter(n : int) {
    let h : int = half(n)?;
    return half(h)?;
}

int main() {
    print(quarter(8) ?? -1);
    let q : int = quarter(6) catch e {
        print("failed: " + e.message);
        return 1;
    };
    print(q);
    return 0;
}
```

```text output
2
failed: the number is odd
```

- `return Error("...")` stands where `throw` stood. It is a normal return, nothing jumps.
- `?` means "if this failed, return the failure to my caller". In Java that happens silently.
- `catch e { ... }` stands after the one call it belongs to, not around a block.
- An index outside an array is a mistake in the program, not a failure to handle. It is a **panic** and cannot be caught.

## async/await and thread pools become spawn

In Java and in JavaScript:

```java
ExecutorService pool = Executors.newFixedThreadPool(2);
Future<Integer> a = pool.submit(() -> load("a"));
Future<Integer> b = pool.submit(() -> load("b"));
System.out.println(a.get() + b.get());
```

```js
const [a, b] = await Promise.all([load("a"), load("b")]);
console.log(a + b);
```

A thread of the operating system is heavy, so Java and C# programs keep a pool of them or use `async`. A saQut thread is a **green thread**, managed by the program itself (the virtual threads of Java 21 are the same idea). While it waits, its core does other work. So waiting code is written like any other code, and no function has to be marked `async`:

```saqut title="two.sqt"
import { sleep } from "thread";

void load(name : string, results : channel<int>) {
    sleep(20); // stands for waiting on the network
    results.send(name.length * 10);
}

int main() {
    let results : channel<int> = channel<int>(2);
    spawn load("a", results);
    spawn load("bb", results);
    let sum = 0;
    for (let i = 0; i < 2; i += 1) {
        sum += results.receive() ?? 0;
    }
    print(sum);
    return 0;
}
```

```text output
30
```

A server can have one thread for each connection. That does not mean a thread for everything: for small work a loop is much faster. See [when not to use spawn](/thread-mistakes/#when-not-to-use-spawn).

## A shared list and a lock become a channel

In Java, several threads add to one list, so the list needs a lock:

```java
List<Integer> list = Collections.synchronizedList(new ArrayList<>());
// every thread: list.add(value);
```

In saQut the threads do not share the list. They send their results, and one thread collects them:

```saqut title="collect.sqt"
void work(n : int, results : channel<int>) {
    results.send(n * n);
}

int main() {
    let results : channel<int> = channel<int>(3);
    for (let i = 1; i <= 3; i += 1) {
        spawn work(i, results);
    }
    let list : int[] = [];
    for (let i = 0; i < 3; i += 1) {
        list.push(results.receive() ?? 0);
    }
    print(list.length);
    return 0;
}
```

```text output
3
```

If you know Go: this is the channel you know. Two things differ. A sent value moves to the receiver and the sender can no longer use it, unless you write [`copy`](/sending-values/). And `receive()` gives an `opt`, which is empty once the channel is closed. When threads really must change one value, there are [locks](/locks/). What `runtime.NumGoroutine()` tells you in Go, [`threadCount()`](/thread-module/#threadcount) tells you here (new in 2.0.1).

## a ? b : c becomes if

```saqut title="choose.sqt"
int main() {
    let age = 20;
    let word : string = if (age >= 18) { yield "adult"; } else { yield "child"; };
    print(word);
    return 0;
}
```

```text output
adult
```

`yield` gives the value of the `if`. You can also do without it: declare the variable first and fill it in a plain `if`. See [yield](/yield/).

Next: [variables](/variables/).
