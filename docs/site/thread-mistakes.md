---
title: "Common Thread Mistakes"
description: "Wrong order, a channel never closed, a value used after it moved, and a thread that panics."
---

## Expecting an order

Nothing says which line is printed first here:

```saqut fragment
spawn say("from the thread");
print("from main");
```

If the order matters, wait for the thread:

```saqut title="fixed.sqt"
void say(text : string, done : channel<bool>) {
    print(text);
    done.send(true);
}

int main() {
    let done : channel<bool> = channel<bool>(1);
    spawn say("from the thread", done);
    let ok : bool = done.receive() ?? false;
    print("from main");
    return 0;
}
```

```text output
from the thread
from main
```

## Forgetting to close

`for..in` over a channel waits until it is closed. Nobody closes this one, so every thread ends up waiting:

```saqut title="forgot.sqt"
void produce(c : channel<int>) {
    c.send(1);
}

int main() {
    let c : channel<int> = channel<int>(1);
    spawn produce(c);
    for (const n : int in c) {
        print(n);
    }
    return 0;
}
```

```text panic
fatal: all green threads are asleep (deadlock)
```

The sender should call `c.close()` when it has sent everything.

## Using a value you gave away

```saqut title="moved.sqt"
struct Job {
    name : string;
}

void run(job : Job) {
    print(job.name);
}

int main() {
    let job : Job = {name = "build"};
    spawn run(job);
    job.name = "test";
    return 0;
}
```

```text error
moved.sqt:12:5: error: `job` is used after it was moved by `spawn` [UseAfterMove]
hint: write `copy` at the send to keep the value
```

Write `spawn run(copy job)` to keep it. See [sending values](/sending-values/).

## A panic in another thread

A panic ends only the thread it happens in. The message is printed, and `main` goes on. Do not wait for an answer from a thread that may have died.

```saqut title="dies.sqt" exit=0
void broken(out : channel<int>) {
    let empty : int[] = [];
    out.send(empty[0]);
}

int main() {
    let out : channel<int> = channel<int>(1);
    spawn broken(out);
    print("main goes on");
    return 0;
}
```

```text panic
main goes on
panic: array index out of bounds at dies.sqt:3:14 (thread spawned at dies.sqt:8:5)
```

The files and connections that the dead thread owns are closed. See [what stops when](/what-stops-when/).

## Waiting inside a lock

Other threads that want the same lock wait as long as you are inside. Do the slow work outside the `lock` block.

## When not to use spawn

A thread is light, but it is not free. Starting it, giving it a value and waiting for its answer all cost time. `spawn` pays off in two cases:

- the thread mostly **waits**: for the network, for a file, for a timer;
- the thread has **a lot to compute**, and another core is free to do it.

Everywhere else a plain call or a loop is faster.

| Do not | Because | Instead |
|---|---|---|
| start a thread for every element of a list | the work is smaller than the cost of starting. | one loop, or a few threads that each take a large part |
| start a thread and wait for it at once | nothing runs side by side; you only added a cost | call the function |
| start more computing threads than the machine has cores | they take turns on the same cores | about one per core |
| start threads without a limit | each one needs memory for its stack, and the system allows only so many (about twenty thousand on many Linux systems); beyond that the program panics | a fixed number of workers |
| let all threads wait for one lock | only one works at a time | give each its own data, add the results up at the end |
| send a big value with `copy` | the whole value is copied | send it without `copy`, or with [`share`](/sending-values/) |

How much does it matter? Measured on a laptop with 4 cores (8 hardware threads):

| Work | How | Time |
|---|---|---|
| square 100,000 numbers | one loop | less than 0.1 ms |
| | a thread for each number | about 500 ms |
| count the primes below 3,000,000 | one thread | 900 ms |
| | 4 threads | 250 ms |
| | 8 threads | 180 ms |
| | 300,000 threads, ten numbers each | 2,800 ms |

The same `spawn` made the second job five times faster, or three times slower.

**A fixed number of workers.** Here four threads take the jobs from one channel. With a million jobs there would still be four threads:

```saqut title="pool.sqt"
int countPrimes(first : int, last : int) {
    let found = 0;
    for (let n : int = first; n < last; n += 1) {
        let prime : bool = n > 1;
        for (let d = 2; d * d <= n; d += 1) {
            if (n % d == 0) {
                prime = false;
                break;
            }
        }
        if (prime) {
            found += 1;
        }
    }
    return found;
}

void worker(starts : channel<int>, results : channel<int>) {
    for (const start : int in starts) {
        results.send(countPrimes(start, start + 1000));
    }
}

int main() {
    let starts : channel<int> = channel<int>(20);
    let results : channel<int> = channel<int>(20);
    for (let i = 0; i < 4; i += 1) {
        spawn worker(starts, results);
    }
    for (let i = 0; i < 20; i += 1) {
        starts.send(i * 1000);
    }
    starts.close();
    let total = 0;
    for (let i = 0; i < 20; i += 1) {
        total += results.receive() ?? 0;
    }
    print(total);
    return 0;
}
```

```text output
2262
```

`worker` stops when `starts` is closed and empty.

Next: [memory](/memory/).
