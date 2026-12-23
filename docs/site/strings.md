---
title: "String Operations"
description: "Search, cut, split and join text."
---

These are the operations on a [`string`](/text/). None of them changes the string; they return a new value.

```saqut title="first.sqt"
int main() {
    let text : string = "  Hello, world  ";
    let clean : string = text.trim();
    print(clean);
    print(clean.length);
    print(clean.slice(0, 5));
    print(clean.at(7));
    return 0;
}
```

```text output
Hello, world
12
Hello
w
```

## Line by line

- `trim()` removes spaces, tabs and line breaks from both ends.
- `slice(a, b)` takes the letters from index `a` up to, not including, `b`.
- `at(i)` is the single letter at index `i`, counting from 0.

## Walking through the letters

There are two ways. When you only need the letters, use `for .. in`. When you also need the position, count with `at(i)`.

```saqut title="letters.sqt"
int main() {
    let word : string = "ışık";
    for (const letter : string in word) {
        print(letter);
    }
    for (let i : int = 0; i < word.length; i += 1) {
        print(i.toString() + ": " + word.at(i));
    }
    print("merhaba".at(1));
    return 0;
}
```

```text output
ı
ş
ı
k
0: ı
1: ş
2: ı
3: k
e
```

`"merhaba".at(1)` is `"e"`, because counting starts at 0. A letter such as `ş` is one letter for `at`, `slice` and `length`, and both ways stay fast on long texts that contain such letters. There is no `word[1]`; write `word.at(1)`.

## Searching and replacing

```saqut title="search.sqt"
int main() {
    let file : string = "report.txt";
    print(file.endsWith(".txt").toString());
    print(file.startsWith("data").toString());
    print(file.contains("port").toString());
    print(file.indexOf(".") ?? -1);
    print(file.replace(".txt", ".md"));
    return 0;
}
```

```text output
true
false
true
6
report.md
```

`indexOf` gives an [`opt<int>`](/optional/): there may be no match.

## Splitting and joining

```saqut title="split.sqt"
int main() {
    let line : string = "red,green,blue";
    let colors : string[] = line.split(",");
    print(colors.length);
    print(colors[1]);
    print(colors.join(" and "));
    return 0;
}
```

```text output
3
green
red and green and blue
```

`join` belongs to `string[]` and puts the separator between the pieces.

## Order and length

`<` and `>` compare texts byte by byte, so every capital letter of the English alphabet comes before every small one. No language rules are applied. `length` counts letters; `byteLength` counts the bytes used to store them.

```saqut title="order.sqt"
int main() {
    print(("apple" < "banana").toString());
    print(("Zoo" < "apple").toString());
    let word : string = "kuş";
    print(word.length);
    print(word.byteLength);
    return 0;
}
```

```text output
true
true
3
4
```

## Common mistakes

```saqut title="out.sqt"
int main() {
    let s : string = "abc";
    print(s.at(5));
    return 0;
}
```

```text panic
panic: array index out of bounds at out.sqt:3:11
```

Square brackets do not work on text; use `at`:

```saqut title="index.sqt"
int main() {
    let s : string = "abc";
    print(s[0]);
    return 0;
}
```

```text error
index.sqt:3:11: error: only an array can be indexed, found string [InvalidOperandType]
```

## Exercise

Count the words in `"one two three"`.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let sentence : string = "one two three";
    print(sentence.split(" ").length);
    return 0;
}
```

```text output
3
```

</details>

Next: [structs](/structs/).
