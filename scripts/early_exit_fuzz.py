#!/usr/bin/env python3
"""Random expressions whose operands leave early (`?`, `return`, `break`, `continue`, `yield`):
the output must be what this script computes, and `saqut run --debug` must end without a leak.

usage: early_exit_fuzz.py <saqut> <seed> <cases>

A program that fails is kept in a new directory `early_exit_fuzz.<seed>.*` (made where the script
runs). The exit code is 1 when something differed.
"""

import os
import random
import subprocess
import sys
import tempfile

CASES_PER_PROGRAM = 50

PRELUDE = """struct Box {
    pieces : string[];
    name : string;
    table : string[];
}
struct Pair {
    left : string;
    right : string[];
}
class Node {
    public head : string;
    Node(head : string, tail : string) {
        this.head = head + tail;
    }
    public virtual string show(more : string) {
        return this.head + more;
    }
}
string text(n : int) {
    return "s" + n.toString();
}
Result<string> give(bad : bool, tag : string) {
    if (bad) {
        return Error("no" + tag);
    }
    return "g" + tag;
}
Result<int> place(bad : bool, tag : string) {
    if (bad) {
        return Error("no" + tag);
    }
    return 0;
}
string glue(a : string, b : string) {
    return a + b;
}
string three(a : string, b : string[], c : string) {
    return a + b[0] + c;
}
string pair(p : Pair) {
    return p.left + p.right[0];
}
string dash(values : string[]) {
    return values.join("-");
}
string both(values : string[]) {
    return values.join(".");
}
"""


class Leave(Exception):
    def __init__(self, kind, value=None):
        self.kind, self.value = kind, value


class Case:
    """One function: its source and what running it does."""

    def __init__(self, rng, number):
        self.random = rng
        self.number = number
        self.tags = 0

    def tag(self):
        self.tags += 1
        return f"t{self.tags}"

    def flag(self, chance=0.2):
        return self.random.random() < chance

    # An expression is (source, evaluate); evaluate(state) returns a string or raises Leave.
    def leaf(self):
        kind = self.random.randrange(6)
        if kind == 0:
            n = self.random.randrange(10)
            return f"text({n})", lambda s: f"s{n}"
        if kind == 1:
            return "box.name", lambda s: s["name"]
        if kind == 2:
            return "box.pieces[0]", lambda s: s["pieces"][0]
        if kind == 3:
            return "local", lambda s: s["local"]
        if kind == 4:
            return '"k"', lambda s: "k"
        return "box.table[0]", lambda s: s["table"]

    def expression(self, depth, loop):
        """`loop`: `break` and `continue` may be written here."""
        if depth <= 0 or self.flag(0.25):
            return self.leaf()
        sub = lambda: self.expression(depth - 1, loop)
        kind = self.random.randrange(16)
        if kind == 0:
            bad, tag = self.flag(), self.tag()

            def propagate(s):
                if bad:
                    raise Leave("error", "no" + tag)
                return "g" + tag

            return f'give({str(bad).lower()}, "{tag}")?', propagate
        if kind == 1:
            (a, x), (b, y) = sub(), sub()
            return f"({a} + {b})", lambda s: x(s) + y(s)
        if kind == 2:
            (a, x), (b, y) = sub(), sub()
            return f"glue({a}, {b})", lambda s: x(s) + y(s)
        if kind == 3:
            (a, x), (b, y), (c, z) = sub(), sub(), sub()
            return f'three({a}, ["" + {b}], {c})', lambda s: x(s) + y(s) + z(s)
        if kind == 4:
            (a, x), (b, y), (c, z) = sub(), sub(), sub()
            return f'both(["" + {a}, {b}, {c}])', lambda s: ".".join([x(s), y(s), z(s)])
        if kind == 5:
            (a, x), (b, y) = sub(), sub()
            return f'pair({{left = {a}, right = ["" + {b}]}})', lambda s: x(s) + y(s)
        if kind == 6:
            (a, x), (b, y), (c, z) = sub(), sub(), sub()
            return f"new Node({a}, {b}).show({c})", lambda s: x(s) + y(s) + z(s)
        if kind == 7:
            return self.choice(sub, loop)
        if kind in (14, 15):
            return self.assigning(sub)
        if kind == 8:
            (a, x), (b, y) = sub(), sub()
            yes = self.flag(0.5)
            return (f"(if ({str(yes).lower()}) {{ yield {a}; }} else {{ yield {b}; }})",
                    lambda s: x(s) if yes else y(s))
        if kind == 9:
            (a, x), (b, y) = sub(), sub()
            n = self.random.randrange(3)
            return (f"(switch ({n}) {{ case 1: yield {a}; default: yield {b}; }})",
                    lambda s: x(s) if n == 1 else y(s))
        if kind == 10:
            (a, x), (b, y) = sub(), sub()
            bad, tag = self.flag(0.4), self.tag()
            return (f'glue({a}, give({str(bad).lower()}, "{tag}") ?? {b})',
                    lambda s: x(s) + (y(s) if bad else "g" + tag))
        if kind == 11:
            (a, x), (b, y) = sub(), sub()
            empty = self.flag(0.4)
            name = "none" if empty else "some"
            return (f"glue({a}, {name} else {{ yield {b}; }})",
                    lambda s: x(s) + (y(s) if empty else "o"))
        if kind == 12:
            (a, x), (b, y) = sub(), sub()
            return f'dash(["" + {a}, {b}])', lambda s: x(s) + "-" + y(s)
        (a, x), (b, y) = sub(), sub()
        return f"({a} + {b}).replace(\"s\", \"z\")", lambda s: (x(s) + y(s)).replace("s", "z")

    def assigning(self, sub):
        """A later operand whose block assigns what an earlier one may have read."""
        earlier, first = self.leaf()
        value, evaluate = sub()
        target, key = self.random.choice(
            [("local", "local"), ("box.name", "name"), ("box.table[0]", "table"),
             ("box.pieces[0]", "pieces")])

        def run(s):
            before = first(s)
            result = evaluate(s)
            if key == "pieces":
                s[key][0] = result
            else:
                s[key] = result
            return before + "w"

        return f'glue({earlier}, none else {{ {target} = {value}; yield "w"; }})', run

    def choice(self, sub, loop):
        """A `catch` operand that yields or leaves."""
        bad, tag = self.flag(0.4), self.tag()
        ways = ["yield", "return", "error"] + (["break", "continue"] * 2 if loop else [])
        way = self.random.choice(ways)
        value, evaluate = sub()
        if way in ("break", "continue"):
            body = f"{way};"
        elif way == "error":
            body = "return e;"
        else:
            body = f"{way} {value};"

        def run(s):
            if not bad:
                return "g" + tag
            if way == "yield":
                return evaluate(s)
            if way == "return":
                raise Leave("return", evaluate(s))
            if way == "error":
                raise Leave("error", "no" + tag)
            raise Leave(way)

        return f'(give({str(bad).lower()}, "{tag}") catch e {{ {body} }})', run

    def statement(self, loop):
        kind = self.random.randrange(6)
        value, evaluate = self.expression(4, loop)
        if kind == 0:
            def push(s):
                s["out"] += evaluate(s)

            return f"out = out + {value};", push
        if kind == 1:
            def name(s):
                s["name"] = evaluate(s)

            return f"box.name = {value};", name
        if kind in (2, 3):
            bad, tag = self.flag(), self.tag()
            compound = "+=" if kind == 3 else "="

            def store(s):
                if bad:
                    raise Leave("error", "no" + tag)
                # a block of the value that assigns an element: `+=` reads the old one first
                old = s["table"]
                early = "box.table[0] = " in value or "box.pieces[0] = " in value
                result = evaluate(s)
                if kind == 3:
                    result = (old if early else s["table"]) + result
                s["table"] = result

            return f'box.table[place({str(bad).lower()}, "{tag}")?] {compound} {value};', store
        if kind == 4:
            def push_member(s):
                s["pieces"].append(evaluate(s))

            return f"box.pieces.push({value});", push_member
        other, second = self.expression(3, loop)

        def use(s):
            s["out"] += evaluate(s) + second(s)

        return f"out = out + glue({value}, {other});", use

    def build(self):
        looped = self.flag(0.5)
        statements = [self.statement(looped) for _ in range(self.random.randrange(1, 4))]
        lines = "\n".join("        " + source for source, _ in statements)
        rounds = 3
        if looped:
            body = f"    for (let i : int = 0; i < {rounds}; i += 1) {{\n{lines}\n    }}"
        else:
            body = lines
        source = f"""Result<string> case{self.number}(box : Box) {{
    let local : string = "l" + text({self.number % 10});
    let out : string = "";
    let some : opt<string> = "o";
    let none : opt<string> = null;
{body}
    return out;
}}
"""
        state = {"name": "n", "pieces": ["p"], "table": "q", "out": "",
                 "local": f"l" + f"s{self.number % 10}"}
        result = None
        try:
            for _ in range(rounds if looped else 1):
                try:
                    for _, run in statements:
                        run(state)
                except Leave as leave:
                    if leave.kind == "break":
                        break
                    if leave.kind != "continue":
                        raise
            result = state["out"]
        except Leave as leave:
            result = leave.value if leave.kind == "return" else "error " + leave.value
        expected = [result, f'{state["name"]} {state["table"]} {len(state["pieces"])} {state["pieces"][-1]}']
        call = f"""    {{
        let box : Box = {{pieces = ["p"], name = "n", table = ["q"]}};
        print(case{self.number}(box) catch e {{ yield "error " + e.message; }});
        print(box.name + " " + box.table[0] + " " + box.pieces.length.toString() + " " + box.pieces[box.pieces.length - 1]);
    }}
"""
        return source, call, expected


def program(rng, count):
    cases = [Case(rng, i).build() for i in range(count)]
    text = PRELUDE + "".join(source for source, _, _ in cases)
    text += "int main() {\n" + "".join(call for _, call, _ in cases) + "    return 0;\n}\n"
    return text, [line for _, _, expected in cases for line in expected]


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    saqut, seed, cases = os.path.abspath(sys.argv[1]), int(sys.argv[2]), int(sys.argv[3])
    rng = random.Random(seed)
    directory = None
    done = bad = errors = 0
    number = 0
    while done < cases and bad <= 5:
        text, expected = program(rng, min(CASES_PER_PROGRAM, cases - done))
        if directory is None:
            directory = tempfile.mkdtemp(prefix=f"early_exit_fuzz.{seed}.", dir=".")
        path = f"{directory}/{number}.sqt"
        with open(path, "w") as file:
            file.write(text)
        try:
            run = subprocess.run([saqut, "run", "--debug", path], capture_output=True, text=True,
                                 timeout=60)
            failure = None
            if run.returncode != 0:
                failure = f"exit {run.returncode}: {(run.stderr + run.stdout)[-400:]}"
            elif run.stdout.splitlines() != expected:
                failure = "output differs"
        except subprocess.TimeoutExpired:
            failure = "timeout"
        if failure:
            bad += 1
            print("FAILED", path, failure)
        else:
            os.remove(path)
        done += len(expected) // 2
        errors += sum(line.startswith("error ") for line in expected)
        number += 1
    if directory and not os.listdir(directory):
        os.rmdir(directory)
    print(f"seed {seed}: {done} cases, {errors} ended with an error, {bad} programs failed")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
