---
title: "random"
description: "Random numbers: repeatable ones and safe ones for secrets."
---

The `random` module gives numbers you cannot predict in advance. There are **two kinds**, and it matters which you use:

| Kind | Functions | For |
|---|---|---|
| fast | `randomInt`, `pick`, `shuffle`, `Random` | games, tests, simulations |
| safe | `secureBytes`, `secureInt`, `uuid` | passwords, keys, tokens |

The fast kind can be predicted by someone who sees some of its output. Never use it for a secret.

## Fast randomness

- `int randomInt(low : int, high : int)`<br />from `low` to `high`, both included, each equally likely
- `long randomLong(low : long, high : long)`<br />the same for `long`
- `double randomDouble()`<br />0 up to but not including 1
- `bool randomBool()`<br />`true` or `false`
- `byte[] randomBytes(count : int)`<br />`count` bytes
- `void shuffle<T>(items : T[])`<br />puts the elements in a random order, in place
- `opt<T> pick<T>(items : T[])`<br />one element, or `null` for an empty array

```saqut title="first.sqt"
import { randomInt, pick, shuffle } from "random";

int main() {
    let die : int = randomInt(1, 6);
    print((die >= 1 && die <= 6).toString());

    let fruits : string[] = ["apple", "pear", "plum"];
    let fruit : string = pick(fruits) ?? "none";
    print(fruits.contains(fruit).toString());

    shuffle(fruits);
    print(fruits.length);
    return 0;
}
```

```text output
true
true
3
```

```saqut title="more.sqt"
import { randomLong, randomDouble, randomBool, randomBytes } from "random";

int main() {
    let big : long = randomLong(1000, 2000);
    let part : double = randomDouble();
    let coin : bool = randomBool();
    let bytes : byte[] = randomBytes(5);
    print((big >= 1000 && big <= 2000).toString());
    print((part >= 0.0 && part < 1.0).toString());
    print((coin || !coin).toString());
    print(bytes.length);
    return 0;
}
```

```text output
true
true
true
5
```

The values differ on every run, so these examples only check that they are in range.

## Repeatable: a seed

A **seed** is a starting number. The same seed gives the same sequence, on every computer. This is useful when a test or a game must be replayed.

`class Random` is made with `new Random(seed)`, where `seed` is a `ulong`. It has `randomInt`, `randomLong`, `randomDouble`, `randomBool`, `randomBytes` and `ulong nextUlong()` (the next 64 bits). These work with a seeded generator too:

- `void shuffleWith<T>(items : T[], generator : Random)`
- `opt<T> pickWith<T>(items : T[], generator : Random)`

```saqut title="seeded.sqt"
import { Random, shuffleWith, pickWith } from "random";

int main() {
    let dice : Random = new Random(2026);
    print(dice.randomInt(1, 6));
    print(dice.randomInt(1, 6));
    print(dice.randomInt(1, 6));
    print(dice.randomLong(0, 1000000000000).toString());
    print(dice.randomDouble().toString());
    print(dice.randomBool().toString());
    print(dice.randomBytes(3).toString());
    print(dice.nextUlong().toString());

    let cards : string[] = ["A", "K", "Q", "J"];
    shuffleWith(cards, dice);
    print(cards.join(" "));
    print(pickWith(cards, dice) ?? "none");
    return 0;
}
```

```text output
5
3
2
351472784123
0.87209225127753
true
[193, 19, 10]
13820447198497471279
Q K J A
K
```

One `Random` object belongs to one thread.

## Safe randomness

These ask the operating system. They return a [`Result`](/errors/) because that request can fail.

- `Result<byte[]> secureBytes(count : int)`<br />`count` safe bytes
- `Result<int> secureInt(low : int, high : int)`<br />from `low` to `high`, both included
- `Result<string> uuid()`<br />a new **UUID**, an identifier of 36 characters such as `3f2a...`, made so that two are practically never the same

```saqut title="secure.sqt"
import { secureBytes, secureInt, uuid } from "random";

Result<void> work() {
    let key : byte[] = secureBytes(32)?;
    print(key.length);
    let pin : int = secureInt(0, 9999)?;
    print((pin >= 0 && pin <= 9999).toString());
    let id : string = uuid()?;
    print(id.length);
    return;
}

int main() {
    work() catch e {
        print(e.message);
    };
    return 0;
}
```

```text output
32
true
36
```

## Mistakes

A `low` greater than `high`, and a negative count, are mistakes in the program and stop it with a panic.

```saqut title="bad.sqt"
import { randomInt } from "random";

int main() {
    print(randomInt(6, 1));
    return 0;
}
```

```text panic
panic: low (6) is greater than high (1) at bad.sqt:4:11
```

## Exercise

Check that two generators with the same seed give the same 100 numbers.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
import { Random } from "random";

int main() {
    let first : Random = new Random(7);
    let second : Random = new Random(7);
    let same : bool = true;
    for (let i : int = 0; i < 100; i += 1) {
        if (first.randomInt(1, 100) != second.randomInt(1, 100)) {
            same = false;
        }
    }
    print(same.toString());
    return 0;
}
```

```text output
true
```

</details>
