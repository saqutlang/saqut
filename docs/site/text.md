---
title: "Text"
description: "A string holds text, written between double quotes."
---

A `string` holds text. Text written in the code goes between double quotes.

```saqut title="first.sqt"
int main() {
    let name = "Ada";
    let greeting : string = "Hello, " + name;
    print(greeting);
    print(greeting.length);
    return 0;
}
```

```text output
Hello, Ada
10
```

## Line by line

- `"Hello, " + name` joins two texts into a new one.
- `greeting.length` is the number of letters in the text.

A string cannot be changed after it is made. Joining gives a new string and leaves the old ones as they were.

## Special characters

A `\` starts an **escape**, a way to write a character that cannot be typed directly:

```saqut title="escape.sqt"
int main() {
    print("first\nsecond");
    print("a\tb");
    print("She said \"yes\"");
    print("C:\\temp");
    return 0;
}
```

```text output
first
second
a	b
She said "yes"
C:\temp
```

| Escape | Character |
|---|---|
| `\n` | new line |
| `\t` | tab |
| `\r` | carriage return |
| `\"` | double quote |
| `\\` | backslash |

Braces are written twice. A single `{` or `}` in a text is kept for a later version of the language, so the compiler refuses it:

```saqut title="braces.sqt"
int main() {
    print("{{ \"name\": \"Ada\" }}");
    return 0;
}
```

```text output
{ "name": "Ada" }
```

| Written | Character |
|---|---|
| `{{` | `{` |
| `}}` | `}` |

## Text and numbers

To join a number to text, turn the number into text first:

```saqut title="numbers.sqt"
int main() {
    let apples = 3;
    print("Apples: " + apples.toString());
    print("Apples: " + (apples as string));
    return 0;
}
```

```text output
Apples: 3
Apples: 3
```

## Common mistake

```saqut title="plusint.sqt"
int main() {
    let apples : int = 3;
    print("Apples: " + apples);
    return 0;
}
```

```text error
plusint.sqt:3:11: error: operator `+` needs operands of the same type, found string and int [TypeMismatch]
hint: convert one side explicitly with `as`
```

Searching, splitting and cutting text are covered in [string operations](/strings/).

## Exercise

Join a first name and a last name with a space between them. Print the result and its length.

<details>
<summary>Answer</summary>

```saqut title="ans.sqt"
int main() {
    let first = "Grace";
    let last = "Hopper";
    let full : string = first + " " + last;
    print(full);
    print(full.length);
    return 0;
}
```

```text output
Grace Hopper
12
```

</details>

Next: [operators](/operators/).
