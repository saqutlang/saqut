---
title: "random"
description: "Random numbers: repeatable ones and safe ones for secrets."
tableOfContents:
  maxHeadingLevel: 4
---

The `random` module gives numbers you cannot predict in advance. There are **two kinds**, and it matters which you use:

| Kind | Functions | For |
|---|---|---|
| fast | `randomInt`, `pick`, `shuffle`, `Random` | games, tests, simulations |
| safe | `secureBytes`, `secureInt`, `uuid` | passwords, keys, tokens |

The fast kind can be predicted by someone who sees some of its output. Never use it for a secret.

## Reference

Names need an import from `"random"`; methods of [`Random`](/random/#random) need none. Only [`secureBytes`](/random/#securebytes), [`secureInt`](/random/#secureint) and [`uuid`](/random/#uuid) are safe for secrets.

**Error types**: an entry names the `type` of its [error](/errors/). "The system's reason" means the type follows what the operating system reports (`NotFound`, `AlreadyExists`, `PermissionDenied`, `InvalidArgument`, `Closed`, `ConnectionFailed`, `TimedOut`, `LimitReached`, `Unsupported` or `Other`), and `e.code` holds its name, such as `"ENOENT"`.

### randomInt

```saqut signature
int randomInt(low : int, high : int)
```

A whole number from `low` to `high`, both included, each equally likely.

**Parameters**

- **low** (`int`): smallest possible value
- **high** (`int`): largest possible value, included

**Errors**: Panics if `low` is greater than `high`.

### pick

```saqut signature
opt<T> pick<T>(items : T[])
```

One element of the array, `null` for an empty one.

**Parameters**

- **items** (`T[]`): the array

### shuffle

```saqut signature
void shuffle<T>(items : T[])
```

Puts the elements in a random order, in place.

**Parameters**

- **items** (`T[]`): the array

### Random

```saqut signature
class Random {
    Random(seed : ulong);
}
```

A generator of your own: the same seed gives the same sequence on every computer. One object belongs to one thread.

**Parameters**

- **seed** (`ulong`): the starting number

#### Random.nextUlong

```saqut signature
ulong nextUlong()
```

The next 64 bits of the sequence.

#### Random.randomInt

```saqut signature
int randomInt(low : int, high : int)
```

As [`randomInt`](/random/#randomint), from this sequence.

**Parameters**

- **low** (`int`): smallest possible value
- **high** (`int`): largest possible value, included

**Errors**: Panics if `low` is greater than `high`.

#### Random.randomLong

```saqut signature
long randomLong(low : long, high : long)
```

As [`randomLong`](/random/#randomlong), from this sequence.

**Parameters**

- **low** (`long`): smallest possible value
- **high** (`long`): largest possible value, included

**Errors**: Panics if `low` is greater than `high`.

#### Random.randomDouble

```saqut signature
double randomDouble()
```

As [`randomDouble`](/random/#randomdouble), from this sequence.

#### Random.randomBool

```saqut signature
bool randomBool()
```

As [`randomBool`](/random/#randombool), from this sequence.

#### Random.randomBytes

```saqut signature
byte[] randomBytes(count : int)
```

As [`randomBytes`](/random/#randombytes), from this sequence.

**Parameters**

- **count** (`int`): how many bytes

**Errors**: Panics if `count` is negative.

### uuid

```saqut signature
Result<string> uuid()
```

A new random identifier (UUID version 4), 36 characters in lower case.

**Errors**: The system cannot give random bytes.

**Error type**: The system's reason.

### secureInt

```saqut signature
Result<int> secureInt(low : int, high : int)
```

Like [`randomInt`](/random/#randomint), fit for secrets.

**Parameters**

- **low** (`int`): smallest possible value
- **high** (`int`): largest possible value, included

**Errors**: The system cannot give random bytes. Panics if `low` is greater than `high`.

**Error type**: The system's reason.

### secureBytes

```saqut signature
Result<byte[]> secureBytes(count : int)
```

`count` bytes fit for passwords, keys and tokens, from the operating system.

**Parameters**

- **count** (`int`): how many bytes

**Errors**: The system cannot give them. Panics if `count` is negative.

**Error type**: The system's reason.

### randomLong

```saqut signature
long randomLong(low : long, high : long)
```

Like [`randomInt`](/random/#randomint), for `long`.

**Parameters**

- **low** (`long`): smallest possible value
- **high** (`long`): largest possible value, included

**Errors**: Panics if `low` is greater than `high`.

### randomDouble

```saqut signature
double randomDouble()
```

A number from 0 up to, not including, 1.

### randomBool

```saqut signature
bool randomBool()
```

`true` or `false`.

### randomBytes

```saqut signature
byte[] randomBytes(count : int)
```

`count` random bytes.

**Parameters**

- **count** (`int`): how many bytes

**Errors**: Panics if `count` is negative.

### shuffleWith

```saqut signature
void shuffleWith<T>(
    items : T[],
    generator : Random
)
```

Like [`shuffle`](/random/#shuffle), in the order a seeded generator gives.

**Parameters**

- **items** (`T[]`): the array
- **generator** (`Random`): a [`Random`](/random/#random)

### pickWith

```saqut signature
opt<T> pickWith<T>(
    items : T[],
    generator : Random
)
```

Like [`pick`](/random/#pick), chosen by a seeded generator.

**Parameters**

- **items** (`T[]`): the array
- **generator** (`Random`): a [`Random`](/random/#random)

## Fast randomness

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

## Safe randomness

These ask the operating system. They return a [`Result`](/errors/) because that request can fail.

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
