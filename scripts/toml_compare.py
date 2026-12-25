#!/usr/bin/env python3
"""Compares std/toml.sqt with Python's tomllib on random and hand broken documents.

usage: scripts/toml_compare.py <path-to-saqut> [first-seed] [count]

Both must accept or reject each document; an accepted one must give the same tree, also after it
went through toString(). Numbers are compared by value, dates by what they mean.
"""
import datetime
import json
import math
import os
import random
import subprocess
import sys
import tempfile
import tomllib

# Reads documents, a zero byte between them, and prints one line of tagged JSON for each.
PROGRAM = r'''
import { parseToml, Toml } from "toml";
import { newJsonObject, newJsonArray, Json } from "json";
import { readFile } from "fs";
import { args } from "sys";

Result<Json> tagged(value : Toml) {
    let out : Json = newJsonObject();
    if (value.isTable()) {
        let members : Json = newJsonObject();
        for (const key : string in value.keys()?) {
            members.set(key, tagged(value.get(key)?)?);
        }
        out.set("table", members);
    } else if (value.isArray()) {
        let elements : Json = newJsonArray();
        for (const each : Toml in value.items()?) {
            elements.push(tagged(each)?);
        }
        out.set("array", elements);
    } else if (value.isString()) {
        out.set("string", value.asString()?);
    } else if (value.isInt()) {
        out.set("integer", value.asLong()?.toString());
    } else if (value.isDouble()) {
        out.set("float", value.asDouble()?.toString());
    } else if (value.isBool()) {
        out.set("bool", value.asBool()?);
    } else {
        out.set("date", value.asDate()?);
    }
    return out;
}

Result<string> answer(text : string) {
    let doc : Toml = parseToml(text)?;
    let first : string = tagged(doc)?.toString()?;
    let written : string = doc.toString()?;
    let back : Toml = parseToml(written) catch e {
        return Error("REWRITE: " + e.message);
    };
    let second : string = tagged(back)?.toString()?;
    let result : Json = newJsonObject();
    result.set("first", first);
    result.set("second", second);
    return result.toString()?;
}

int main() {
    let data : byte[] = readFile(args()[0]) catch e {
        print(e.message);
        return 1;
    };
    let start : int = 0;
    for (let i : int = 0; i < data.length; i += 1) {
        if (data[i] == 0) {
            let line : string = answer(data.slice(start, i) as string) catch e {
                let failure : Json = newJsonObject();
                failure.set("error", e.message);
                yield failure.toString() catch other {
                    yield "{{\"error\":\"unprintable\"}}";
                };
            };
            print(line);
            start = i + 1;
        }
    }
    return 0;
}
'''

KEYS = ["a", "b", "c", "d-e", "f_1", "1", '"g h"', "'i.j'", '""']


def key(rng):
    parts = [rng.choice(KEYS) for _ in range(rng.choice([1, 1, 1, 2, 3]))]
    return rng.choice([".", ".", " . "]).join(parts)


def string(rng):
    pieces = ["x", " ", "é", "😀", "#", "=", "\\n", "\\t", '\\"', "\\\\", "\\u00e9", "\\U0001F600",
              "'", "\t", "[", "{"]
    body = "".join(rng.choice(pieces) for _ in range(rng.randrange(8)))
    form = rng.randrange(4)
    if form == 0:
        return '"%s"' % body
    if form == 1:
        return "'%s'" % body.replace("'", "")
    if form == 2:
        extra = rng.choice(["", "\n", '"', '""', "\\\n   ", "\r\n"])
        return '"""%s%s%s"""' % (rng.choice(["", "\n"]), body, extra + "y")
    return "'''%s%s'''" % (rng.choice(["", "\n"]), body.replace("'", "") + rng.choice(["", "'", "''"]))


def scalar(rng):
    kind = rng.randrange(6)
    if kind == 0:
        return string(rng)
    if kind == 1:
        number = rng.choice([0, 1, -1, 1000, 2**31, 2**63 - 1, -2**63, rng.randrange(-10**9, 10**9)])
        return rng.choice([str(number), format(number, "_d"), hex(abs(number) % 2**63),
                           oct(abs(number) % 2**63), bin(abs(number) % 2**63)])
    if kind == 2:
        return rng.choice(["1.5", "-0.0", "+3.25", "1e5", "6.02E+23", "1_0.0_1e1_0", "inf", "-inf",
                           "+nan", "1e-400", "%r" % rng.uniform(-1e10, 1e10)])
    if kind == 3:
        return rng.choice(["true", "false"])
    day = "%04d-%02d-%02d" % (rng.randrange(1, 9999), rng.randrange(1, 13), rng.randrange(1, 29))
    time = "%02d:%02d:%02d" % (rng.randrange(24), rng.randrange(60), rng.randrange(60))
    time += rng.choice(["", ".5", ".123456"])
    if kind == 4:
        return rng.choice([day, time])
    return day + rng.choice("T t") + time + rng.choice(["", "Z", "z", "+05:30", "-00:00"])


def value(rng, depth):
    kind = rng.randrange(10 if depth < 3 else 8)
    if kind == 8:
        items = [value(rng, depth + 1) for _ in range(rng.randrange(4))]
        body = rng.choice([", ", ",\n ", ", # c\n"]).join(items)
        return "[%s%s]" % (body, rng.choice(["", ",", "\n"]) if items else "")
    if kind == 9:
        return "{%s}" % ", ".join("%s = %s" % (key(rng), value(rng, depth + 1))
                                  for _ in range(rng.randrange(3)))
    return scalar(rng)


def document(rng):
    lines = []
    for _ in range(rng.randrange(1, 10)):
        kind = rng.randrange(10)
        if kind == 0:
            lines.append("[%s]" % key(rng))
        elif kind == 1:
            lines.append("[[%s]]" % key(rng))
        elif kind == 2:
            lines.append(rng.choice(["", "# comment", "  \t"]))
        else:
            lines.append("%s = %s%s" % (key(rng), value(rng, 0), rng.choice(["", " # c"])))
    return rng.choice(["\n", "\r\n"]).join(lines) + "\n"


def broken(rng, text):
    letters = list(text)
    for _ in range(rng.randrange(1, 4)):
        at = rng.randrange(len(letters) + 1)
        action = rng.randrange(3)
        if action == 0 and letters:
            del letters[min(at, len(letters) - 1)]
        elif action == 1:
            letters.insert(at, rng.choice(list("[]{}=,.\"'\\#\n\r \t_+-:0e9xTZ\x01\x7f")))
        elif letters:
            letters.insert(at, letters[rng.randrange(len(letters))])
    return "".join(letters)


BY_HAND = [
    "a=1\na=2", "[a]\n[a]", "[a.b]\n[a]\nb.c=1", "[a.b.c]\n[a]\nb.d=1", "a.b=1\n[a]", "a.b.c=1\n[a.d]",
    "[[a]]\n[a]", "[a]\n[[a]]", "a=[]\n[[a]]", "a=[{}]\n[a.b]", "a={b=1}\n[a.c]", "a={b={}}\na.b.c=1",
    "[[a]]\nb.c=1\n[[a]]\nb.c=2", "[a]\nb.c=1\n[a.b]", "[a]\nb.c=1\n[a.b.d]", "[x.y.z]\n[x]\ny.q=1\n[x.y]",
    "a={b=1,}", "a={\n}", "a=[,]", "a=[1,,]", "a=01", "a=+0x1", "a=1.e5", "a=.1", "a=1__0", "a=_1",
    "a=\"\\x41\"", "a=\"\"\"a\"\"\"\"\"\"", "a=1979-02-30", "a=07:32", "a=1979-05-27T07:32:00+24:00",
    "a=1 b=2", "a", "[]", "[a.]", ".a=1", "a..b=1", "\"\"\"k\"\"\"=1", "a=\r", "a=1\r", "\ufeffa=1",
]


def date_of(text):
    """The meaning of a date or time as tomllib would give it."""
    return tomllib.loads("v = " + text)["v"]


def same(ours, theirs):
    (kind, body), = ours.items()
    if kind == "table":
        return (isinstance(theirs, dict) and list(body) == list(theirs) and
                all(same(body[k], theirs[k]) for k in body))
    if kind == "array":
        return (isinstance(theirs, list) and len(body) == len(theirs) and
                all(same(a, b) for a, b in zip(body, theirs)))
    if kind == "string":
        return type(theirs) is str and body == theirs
    if kind == "integer":
        return type(theirs) is int and int(body) == theirs
    if kind == "float":
        if type(theirs) is not float:
            return False
        number = float(body)
        return math.isnan(number) and math.isnan(theirs) or number == theirs
    if kind == "bool":
        return type(theirs) is bool and body == theirs
    return isinstance(theirs, (datetime.date, datetime.time)) and date_of(body) == theirs


def expected(text):
    """What tomllib says, or None for a document it refuses. Its integers have no limit and its
    floats overflow to infinity; we refuse both, as TOML asks for 64 bits."""
    def number(written):
        result = float(written)
        if math.isinf(result) and "inf" not in written:
            raise ValueError("too big")
        return result

    def wide(item):
        if isinstance(item, dict):
            return all(wide(v) for v in item.values())
        if isinstance(item, list):
            return all(wide(v) for v in item)
        return type(item) is not int or -2**63 <= item < 2**63

    try:
        tree = tomllib.loads(text.removeprefix("\ufeff"), parse_float=number)
    except ValueError:
        return None
    return tree if wide(tree) else None


def main():
    saqut = os.path.abspath(sys.argv[1])
    first = int(sys.argv[2]) if len(sys.argv) > 2 else 1
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
    documents = list(BY_HAND)
    for seed in range(first, first + count):
        rng = random.Random(seed)
        text = document(rng)
        documents.append(text if seed % 2 else broken(rng, text))
    documents = [d for d in documents if "\0" not in d]
    with tempfile.TemporaryDirectory() as folder:
        program = os.path.join(folder, "toml_dump.sqt")
        data = os.path.join(folder, "documents")
        with open(program, "w", encoding="utf-8") as out:
            out.write(PROGRAM)
        with open(data, "wb") as out:
            out.write(b"".join(d.encode("utf-8") + b"\0" for d in documents))
        run = subprocess.run([saqut, "run", program, "--", data], capture_output=True, timeout=600)
    lines = run.stdout.decode("utf-8").split("\n")[:-1]
    if run.returncode != 0 or len(lines) != len(documents):
        print("the program failed: exit %d, %d of %d answers\n%s" %
              (run.returncode, len(lines), len(documents), run.stderr.decode()[-2000:]))
        return 1
    failures = 0
    accepted = 0
    for text, line in zip(documents, lines):
        answer = json.loads(line)
        theirs = expected(text)
        if "error" in answer:
            good = theirs is None and not answer["error"].startswith("REWRITE")
        else:
            accepted += 1
            good = (theirs is not None and same(json.loads(answer["first"]), theirs) and
                    same_after_writing(answer, theirs))
        if not good:
            failures += 1
            if failures <= 10:
                print("differs: %r\n  saqut: %s\n  python: %r" % (text, line[:300], theirs))
    print("toml compare: %d documents, %d accepted, %d refused, %d differences" %
          (len(documents), accepted, len(documents) - accepted, failures))
    return 1 if failures else 0


def same_after_writing(answer, theirs):
    """toString() writes plain keys before sections, so the order of keys may differ."""
    def unordered(tree, item):
        (kind, body), = tree.items()
        if kind == "table":
            return (isinstance(item, dict) and set(body) == set(item) and
                    all(unordered(body[k], item[k]) for k in body))
        if kind == "array":
            return (isinstance(item, list) and len(body) == len(item) and
                    all(unordered(a, b) for a, b in zip(body, item)))
        return same(tree, item)

    return unordered(json.loads(answer["second"]), theirs)


if __name__ == "__main__":
    sys.exit(main())
