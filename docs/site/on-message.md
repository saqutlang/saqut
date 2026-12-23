---
title: "onMessage"
description: "onMessage registers a lambda that runs for every value arriving on a channel."
---

`receive` makes a thread stop and wait. `onMessage` says instead: "when a value arrives, run this". It takes a [lambda](/lambdas/).

```saqut title="first.sqt"
void producer(orders : channel<int>) {
    orders.send(10);
    orders.send(20);
    orders.send(30);
    orders.close();
}

int main() {
    let orders : channel<int> = channel<int>(8);
    let total : int = 0;

    orders.onMessage(void(amount : int) {
        total += amount;
        print(total);
    });

    spawn producer(orders);
    print("main has finished its own work");
    return 0;
}
```

```text output
main has finished its own work
10
30
60
```

## Line by line

- `onMessage` only registers the lambda; nothing runs yet.
- The callback runs on the thread that registered it, when that thread has nothing else to do: here, after `main` returns.
- Because it is the same thread, the lambda can change `total` without a lock.
- After `main` returns, the program keeps waiting while a channel with a callback is open. **Close the channel** or the program never ends.

## Another example

```saqut title="two.sqt"
void send(c : channel<string>, text : string) {
    c.send(text);
    c.close();
}

int main() {
    let news : channel<string> = channel<string>(1);
    let count : int = 0;
    news.onMessage(void(text : string) {
        count += 1;
        print(count.toString() + ": " + text);
    });
    spawn send(news, "first news");
    return 0;
}
```

```text output
1: first news
```

## Exercise

Send the numbers 1 to 3 from a thread and print the square of each with `onMessage`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
void producer(c : channel<int>) {
    for (let i : int = 1; i <= 3; i += 1) {
        c.send(i);
    }
    c.close();
}

int main() {
    let c : channel<int> = channel<int>(3);
    c.onMessage(void(n : int) {
        print(n * n);
    });
    spawn producer(c);
    return 0;
}
```

```text output
1
4
9
```

</details>

Next: [sending values](/sending-values/).
