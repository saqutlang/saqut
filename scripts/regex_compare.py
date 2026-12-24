#!/usr/bin/env python3
"""Compares std/regex.sqt with Python's `re` on random patterns and texts.

One saQut process reads all cases from stdin (one line per case, every part in hex) and prints one
line per case; the same line is built here from `re`. Usage:
    scripts/regex_compare.py SAQUT [--pairs N] [--seed S] [--run | --build]
"""
import argparse
import pathlib
import random
import re
import signal
import subprocess
import sys
import tempfile
import warnings

PROGRAM = r'''
import { compileRegex, Regex, Match } from "regex";
import { readAll } from "stdin";
import { decode } from "utf8";
import { hexDecode, hexEncode } from "encoding";

string unhex(text : string) {
    let data : byte[] = hexDecode(text) catch e { return "<bad hex>"; };
    return decode(data) catch e { yield "<bad utf8>"; };
}

string hex(text : string) {
    return hexEncode(text as byte[]);
}

string shown(found : Match) {
    let line : string = (found.start as string) + "," + (found.end as string) + "," + hex(found.text);
    for (const part : opt<string> in found.groups) {
        let value : string = part else {
            line = line + ",-";
            continue;
        };
        line = line + ",=" + hex(value);
    }
    return line;
}

string answer(pattern : string, flags : string, text : string, replacement : string) {
    let regex : Regex = compileRegex(pattern, flags) catch e {
        return "E " + hex(e.message);
    };
    let parts : string[] = [];
    if (regex.matches(text)) {
        parts.push("y");
    } else {
        parts.push("n");
    }
    for (const found : Match in regex.findAll(text)) {
        parts.push(shown(found));
    }
    let pieces : string[] = [];
    for (const piece : string in regex.split(text)) {
        pieces.push(hex(piece));
    }
    parts.push("s:" + pieces.join(","));
    parts.push("r:" + hex(regex.replace(text, replacement)));
    return parts.join(" ");
}

int main() {
    let input : string = readAll() catch e {
        print(e.message);
        return 1;
    };
    for (const line : string in input.split("\n")) {
        if (line == "") {
            continue;
        }
        let part : string[] = line.split("\t");
        print(answer(unhex(part[0]), part[1], unhex(part[2]), unhex(part[3])));
    }
    return 0;
}
'''

# Letters of the texts and literals. İ and ı are left out: Python's IGNORECASE pairs them with
# i and I, simple case folding does not.
LETTERS = list("aaaabbbbccAB01 _-.\n") + ["ç", "Ç", "ş", "é", "σ", "Σ", "ς", "😀", "١", "k", "K",
                                           "\u212a", "s", "ſ", "\t", "\u00a0", "ß", "ẞ"]


def literal(rng):
    letter = rng.choice(LETTERS)
    if letter == "\n":
        return r"\n"
    if letter == "\t":
        return r"\t"
    if letter in ".-":
        return "\\" + letter
    if rng.random() < 0.04:
        return r"\u{%X}" % ord(letter)
    return letter


def char_class(rng):
    items = []
    for _ in range(rng.randint(1, 4)):
        kind = rng.random()
        if kind < 0.2:
            items.append(rng.choice([r"\d", r"\w", r"\s", r"\D", r"\W", r"\S"]))
        elif kind < 0.45:
            items.append(rng.choice(["a-c", "A-Z", "0-9", "a-z", "α-ω", "à-ÿ", "b-b"]))
        else:
            items.append(literal(rng))
    return "[" + ("^" if rng.random() < 0.3 else "") + "".join(items) + "]"


class Generator:
    def __init__(self, rng):
        self.rng = rng
        self.groups = 0
        self.names = []

    def atom(self, depth):
        kind = self.rng.random()
        if depth < 3 and kind < 0.28:
            style = self.rng.random()
            if style < 0.4:
                return "(?:" + self.choice(depth + 1) + ")", True
            self.groups += 1
            if style < 0.8:
                return "(" + self.choice(depth + 1) + ")", True
            name = "g%d" % self.groups
            self.names.append(name)
            return "(?<%s>%s)" % (name, self.choice(depth + 1)), True
        if kind < 0.38:
            return char_class(self.rng), True
        if kind < 0.45:
            return ".", True
        if kind < 0.51:
            return self.rng.choice([r"\d", r"\w", r"\s", r"\D", r"\W", r"\S"]), True
        if kind < 0.59:
            return self.rng.choice(["^", "$", r"\b", r"\B"]), False
        return literal(self.rng), True

    def repeat(self):
        low = self.rng.randint(0, 3)
        form = self.rng.choice(["*", "*", "+", "?", "{%d}" % low, "{%d,}" % low,
                                "{%d,%d}" % (low, low + self.rng.randint(0, 3))])
        return form + ("?" if self.rng.random() < 0.3 else "")

    def sequence(self, depth):
        parts = []
        for _ in range(self.rng.choice([0, 1, 1, 2, 2, 3, 4])):
            text, repeatable = self.atom(depth)
            if repeatable and self.rng.random() < 0.4:
                text += self.repeat()
            parts.append(text)
        return "".join(parts)

    def choice(self, depth):
        count = self.rng.choice([1, 1, 1, 1, 2, 2, 3])
        return "|".join(self.sequence(depth) for _ in range(count))


def make_case(rng):
    generator = Generator(rng)
    pattern = generator.choice(0)
    flags = "".join(flag for flag in "ims" if rng.random() < 0.2)
    text = "".join(rng.choice(LETTERS) for _ in range(rng.choice([0, 1, 2, 3, 5, 8, 12, 20, 40])))
    pieces = ["<", "-", "$$", "$0"]
    pieces += ["$%d" % n for n in range(1, generator.groups + 1)]
    pieces += ["${%s}" % name for name in generator.names]
    pieces += ["$" + name + " " for name in generator.names]
    replacement = "".join(rng.choice(pieces) for _ in range(rng.randint(0, 3)))
    return pattern, flags, text, replacement


def hexed(text):
    return text.encode().hex()


def expand(match, replacement):
    def one(found):
        word = found.group(0)
        if word == "$$":
            return "$"
        key = word[1:].strip("{}")
        value = match.group(int(key) if key.isdigit() else key)
        return value or ""

    return re.sub(r"\$\$|\$\d+|\$\{\w+\}|\$[A-Za-z_]\w*", one, replacement)


def expected(case):
    pattern, flags, text, replacement = case
    pattern = pattern.replace("(?<", "(?P<")
    pattern = re.sub(r"\\u\{([0-9A-F]+)\}", lambda m: "\\U%08x" % int(m[1], 16), pattern)
    bits = 0
    for flag in flags:
        bits |= {"i": re.I, "m": re.M, "s": re.S}[flag]
    regex = re.compile(pattern, bits)
    parts = ["y" if regex.search(text) else "n"]
    for match in regex.finditer(text):
        line = "%d,%d,%s" % (match.start(), match.end(), hexed(match.group()))
        for value in match.groups():
            line += ",-" if value is None else ",=" + hexed(value)
        parts.append(line)
    parts.append("s:" + ",".join(hexed(piece or "") for piece in regex.split(text)))
    parts.append("r:" + hexed(regex.sub(lambda m: expand(m, replacement), text)))
    return " ".join(parts)


class Slow(Exception):
    """`re` backtracks and some random patterns take it forever; such a case is drawn again."""


def too_slow(number, frame):
    raise Slow


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("saqut")
    parser.add_argument("--pairs", type=int, default=20000)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--build", action="store_true", help="compile to a binary first")
    options = parser.parse_args()
    warnings.simplefilter("ignore")
    rng = random.Random(options.seed)
    cases, wanted, redrawn = [], [], 0
    signal.signal(signal.SIGALRM, too_slow)
    while len(cases) < options.pairs:
        case = make_case(rng)
        signal.setitimer(signal.ITIMER_REAL, 0.05)
        try:
            line = expected(case)
        except Slow:
            redrawn += 1
            continue
        finally:
            signal.setitimer(signal.ITIMER_REAL, 0)
        cases.append(case)
        wanted.append(line)
    feed = "".join("\t".join([hexed(c[0]), c[1], hexed(c[2]), hexed(c[3])]) + "\n" for c in cases)
    saqut = str(pathlib.Path(options.saqut).resolve())
    with tempfile.TemporaryDirectory() as folder:
        source = pathlib.Path(folder) / "regex_compare.sqt"
        source.write_text(PROGRAM)
        command = [saqut, str(source)]
        if options.build:
            binary = str(pathlib.Path(folder) / "regex_compare")
            subprocess.run([saqut, "build", str(source), "-o", binary], check=True)
            command = [binary]
        done = subprocess.run(command, input=feed, capture_output=True, text=True, timeout=900)
    got = done.stdout.splitlines()
    wrong = [i for i in range(len(cases)) if i >= len(got) or got[i] != wanted[i]]
    matched = sum(1 for line in wanted if line.startswith("y"))
    print("seed %d: %d pairs, %d with a match, %d redrawn (too slow for re), %d differences, exit %d"
          % (options.seed, len(cases), matched, redrawn, len(wrong), done.returncode))
    if done.stderr:
        print(done.stderr[:2000])
    for i in wrong[:8]:
        print("case", i, repr(cases[i]))
        print("  python", wanted[i])
        line = got[i] if i < len(got) else "<nothing>"
        if line.startswith("E "):
            line = "error: " + bytes.fromhex(line[2:]).decode()
        print("  saqut ", line)
    return 1 if wrong or done.returncode else 0


if __name__ == "__main__":
    sys.exit(main())
