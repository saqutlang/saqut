---
title: "Lambdas"
description: "A lambda is a function without a name, written where it is passed."
---

A **lambda** is a function without a name, written directly in a call. It lets one function ask you "what should I do with each element?".

```saqut title="first.sqt"
int count(numbers : int[], check : bool(int)) {
    let found = 0;
    for (const n : int in numbers) {
        if (check(n)) {
            found += 1;
        }
    }
    return found;
}

int main() {
    let numbers : int[] = [3, 8, 12, 5];
    print(count(numbers, bool(n : int) { return n > 4; }));
    return 0;
}
```

```text output
3
```

## Line by line

- `check : bool(int)` is a parameter that takes a function: from an `int` to a `bool`.
- `bool(n : int) { return n > 4; }` is the lambda: result type, parameters, body.

## The array members that take a lambda

```saqut title="members.sqt"
int main() {
    let prices : int[] = [120, 40, 75];
    let limit = 50;

    let expensive : int[] = prices.filter(bool(p : int) { return p > limit; });
    let doubled : int[] = prices.map(int(p : int) { return p * 2; });
    let sum : int = prices.reduce(0, int(total : int, p : int) { return total + p; });

    print(expensive.toString());
    print(doubled.toString());
    print(sum);
    return 0;
}
```

```text output
[120, 75]
[240, 80, 150]
235
```

The lambda can read the local variables around it, such as `limit`. It can also change them:

```saqut title="outer.sqt"
int main() {
    let total = 0;
    let numbers : int[] = [1, 2, 3];
    numbers.forEach(void(n : int) {
        total += n;
    });
    print(total);
    return 0;
}
```

```text output
6
```

Others are `find`, `findIndex`, `any`, `all`, `count` and `sortBy`:

```saqut title="sortby.sqt"
struct City {
    name : string;
    people : int;
}

int main() {
    let cities : City[] = [{name = "B", people = 30}, {name = "A", people = 10}];
    cities.sortBy(int(c : City) { return c.people; });
    print(cities[0].name);
    return 0;
}
```

```text output
A
```

## Any result type

The result type of a lambda can be any type: `int[](n : int) {...}`, `opt<int>() {...}`, `Result<int>(x : int) {...}`, or `Result<void>() { return; }`. Inside a lambda that returns a [`Result`](/errors/), `?` and `return Error("...")` work as they do in a function. They leave the lambda, not the function around it:

```saqut title="result.sqt"
Result<int> total(texts : string[], read : Result<int>(string)) {
    let sum = 0;
    for (const t : string in texts) {
        sum += read(t)?;
    }
    return sum;
}

Result<int> prices(texts : string[]) {
    return total(texts, Result<int>(t : string) {
        let n : int = int.parse(t)?;
        if (n < 0) {
            return Error("a price cannot be negative");
        }
        return n;
    });
}

int main() {
    let good : int = prices(["4", "6"]) catch e {
        print(e.message);
        yield 0;
    };
    print(good);
    let bad : int = prices(["4", "-6"]) catch e {
        print(e.message);
        yield 0;
    };
    return 0;
}
```

```text output
10
a price cannot be negative
```

Here `read(t)?` passes the lambda's error on to the caller of `total`.

## Limits

A lambda is written only as an argument of a call. It cannot be kept in a variable or returned, and a named function cannot be passed in its place; wrap it in a lambda.

## Common mistake

```saqut title="store.sqt"
int main() {
    let f : bool(int) = bool(n : int) { return n > 0; };
    return 0;
}
```

```text error
store.sqt:2:13: error: a function type can only be the type of a parameter [InvalidFunctionValue]
hint: a function cannot be stored, returned or kept in a field; pass a lambda as an argument instead
store.sqt:2:25: error: a lambda can only be written as an argument of a call [InvalidFunctionValue]
hint: it cannot be stored, returned or kept in a field
```

## Exercise

From `["a", "tree", "is", "green"]`, keep the words longer than two letters.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let words : string[] = ["a", "tree", "is", "green"];
    let longer : string[] = words.filter(bool(w : string) { return w.length > 2; });
    print(longer.toString());
    return 0;
}
```

```text output
["tree", "green"]
```

</details>

Next: [classes and interfaces](/classes/).
