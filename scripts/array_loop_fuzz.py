#!/usr/bin/env python3
"""Random array loops: `-O3` against `-O0 --preempt=off` (the loops as written) must give the same
output and the same panic lines.

usage: array_loop_fuzz.py <saqut> <seed> <seconds> [all]

By default only loop shapes that reach the fast path of array loop versioning
(src/backend/ArrayLoopVersioning.cpp) are generated, with bounds one off on both sides and counters
near the ends of `int`, plus a few loops that must stay as written (they resize an array). With
`all`, any shape is generated. A run also fails when no loop was versioned at all.

Programs that differ are kept in a new directory `array_loop_fuzz.<seed>.*` (made where the script
runs). The exit code is 1 when something differed.
"""

import os
import random
import subprocess
import sys
import tempfile
import time

INT_MAX = 2147483647
INT_MIN = -2147483648
CASES_PER_PROGRAM = 12
# no optimization and no preemption polls: neither versioned nor split loops
REFERENCE = ["-O0", "--preempt=off"]


class Generator:
    def __init__(self, seed, everything):
        self.random = random.Random(seed)
        self.everything = everything

    def pick(self, *choices):
        return self.random.choice(choices)

    def index(self, counter, edge, base):
        """An index expression of `counter`; `base` is where a counter near a limit starts."""
        if base is not None:
            return self.pick(f"{counter} - {base}", f"{base} - {counter}", f"{counter} - {base}")
        offset = self.pick(0, 0, 1, 1, 2)
        return self.pick(
            counter, counter, counter, counter,
            f"{counter} + {offset}", f"{counter} - {offset}",
            f"{edge} - {counter}", str(offset),
        )

    def statement(self, counter, kind, edge, base=None, inner=False):
        one = "1.0" if kind == "double" else "1"

        def place():
            if inner and self.random.random() < 0.5:
                return f"i * k + {counter}"
            return self.index(counter, edge, base)

        def array():
            return self.pick("a", "b", "c")

        roll = self.random.random()
        if roll < 0.3:
            return f"s = s + {array()}[{place()}];"
        if roll < 0.6:
            return f"{array()}[{place()}] = {array()}[{place()}] + {one};"
        if roll < 0.8:  # a header read inside an `if`
            test = self.pick(f"{counter} == {self.pick(0, 1, 7)}", f"a[{place()}] > {one}")
            return f"if ({test}) {{ {array()}[{place()}] = {one}; }}"
        if roll < 0.9:
            leave = self.pick("break;", "continue;")
            return f"if ({counter} == {self.pick(2, 9)}) {{ {leave} }}"
        if roll < 0.95:
            return f"s = s + {array()}[{place()}] + {array()}[{place()}];"
        return f"s = s + {array()}[{place()}];"

    def resizing_statement(self, counter):
        """Changes what a later step sees: such a loop must stay as written."""
        array = self.pick("a", "a", "a", "b")
        roll = self.random.random()
        if roll < 0.2:
            return f"if ({counter} == {self.pick(0, 1, 2)}) {{ shorten({array}, 2); }}"
        if roll < 0.4:  # a call at every step: nothing about the array may be kept across it
            return f"shorten({array}, {counter} / {self.pick(2, 4, 8)});"
        if roll < 0.5:
            return f"{array}.pop();"
        if roll < 0.85:
            return f"if ({counter} == {self.pick(0, 1, 3)}) {{ {array} = c; }}"
        return f"if ({counter} < 3) {{ {array}.push(a[0]); }}"

    def body(self, counter, kind, edge, base=None, inner=False):
        count = self.pick(1, 1, 2)
        return " ".join(self.statement(counter, kind, edge, base, inner) for _ in range(count))

    def head(self, counter, low, bound):
        """A `for` head of one of the split shapes, `bound` being its far end."""
        step = self.pick(1, 1, 1, 2, 3)
        move = self.pick(f"{counter} += {step}", f"{counter} = {counter} + {step}")
        if self.random.random() < 0.3:
            move = self.pick(f"{counter} -= {step}", f"{counter} = {counter} - {step}")
            compare = self.pick(">=", ">")
            low = self.pick("lo", "lo", low)  # a bound the compiler cannot see
            return f"let {counter} : int = {bound} - {self.pick(1, 1, 0)}; {counter} {compare} {low}; {move}"
        compare = self.pick("<", "<", "<=")
        return f"let {counter} : int = {low}; {counter} {compare} {bound}; {move}"

    def limit_loop(self, kind):
        """A counter at the top or the bottom of `int`: it may wrap."""
        step = self.pick(1, 2, 3)
        near = self.pick(3, 4, 5, 9)
        slack = self.pick(0, 1, 1, 2, 3)
        if self.random.random() < 0.5:
            first = INT_MAX - near
            head = f"let i : int = {first}; i {self.pick('<', '<=')} {INT_MAX - slack}; i += {step}"
        else:
            first = INT_MIN + near
            bound = f"0 - {INT_MAX - slack + 1}" if slack else f"0 - {INT_MAX} - 1"
            head = f"let i : int = 0 - {-first - 1} - 1; i {self.pick('>', '>=')} limit; i -= {step}"
            declare = f"let limit : int = {bound}; "
            base = f"(0 - {-first - 1} - 1)"
            return f"{declare}for ({head}) {{ s = s + a[i - {base}]; {self.body('i', kind, '7', base)} }}"
        # the unconditional access ends a loop whose counter wraps
        return f"for ({head}) {{ s = s + a[i - {first}]; {self.body('i', kind, '7', str(first))} }}"

    def loop(self, kind):
        roll = self.random.random()
        if roll < 0.12:
            return self.limit_loop(kind)
        low = self.pick("0", "0", "0", "1", "2", "lo")
        bound = self.pick("n", "n", "n", "hi", "a.length", "a.length", "b.length")
        edge = self.pick("n", "n - 1", "n - 1", "k", "7")
        if roll < 0.22:  # stays as written: resizes
            resize = self.resizing_statement("i")
            return (f"for (let i : int = {low}; i < {self.pick('a.length', 'a.length', 'n')}; i += 1)"
                    f" {{ {resize} s = s + a[i]; {self.body('i', kind, edge)} }}")
        if roll < 0.37:
            inner_bound = self.pick("k", "k", "a.length")
            first = self.pick(0, 0, 1)
            compare = self.pick("<", "<", "<=")
            return (f"for (let i : int = 0; i < n; i += 1) {{ for (let j : int = {first}; "
                    f"j {compare} {inner_bound}; j += 1) {{ {self.body('j', kind, edge, inner=True)} }} }}")
        if roll < 0.45:
            return f"let i : int = {low}; while (i < {bound}) {{ {self.statement('i', kind, edge)} i += 1; }}" \
                .replace("continue;", "break;")
        return f"for ({self.head('i', low, bound)}) {{ {self.body('i', kind, edge)} }}"

    def case(self, number):
        kind = self.pick("int", "int", "long", "double", "byte", "uint")
        big = self.random.random() < 0.1
        n = self.pick(0, 1, 2, 5, 8, 16, 17, 33)
        off = [0, 0, 0, 1, 1, 2, -1, 3]
        if self.everything:
            off += [4, 60, 200, 1200]
        lengths = [max(0, n + self.pick(*off)) for _ in range(3)]
        low = self.pick(0, 0, 1, 2, -1, -1, n)
        high = self.pick(n, n, n + 1, n - 1, 0, INT_MAX if big else n)
        step = self.pick(1, 1, 2, max(1, n // 4), n, 0, -1)
        one, two, three = ("1.0", "2.0", "3.0") if kind == "double" else ("1", "2", "3")
        second = "a" if self.random.random() < 0.15 else f"{kind}.create(lb, {two})"
        zero = "0.0" if kind == "double" else "0"
        text = f"""void f{number}(la : int, lb : int, lc : int, n : int, lo : int, hi : int, k : int) {{
    let a : {kind}[] = {kind}.create(la, {one}); let b : {kind}[] = {second};
    let c : {kind}[] = {kind}.create(lc, {three}); let s : {kind} = {zero};
    {self.loop(kind)}
    print("f{number} " + s.toString() + a.toString() + b.toString() + c.toString());
}}"""
        call = f"spawn f{number}({lengths[0]}, {lengths[1]}, {lengths[2]}, {n}, {low}, {high}, {step});"
        return text, call

    def program(self):
        cases = [self.case(i) for i in range(CASES_PER_PROGRAM)]
        shorten = """void shorten(values : int[], times : int) {
    if (times > 0) { shorten(values, times - 1); if (values.length > 0) { values.pop(); } }
}"""
        helpers = [shorten.replace("int[]", f"{kind}[]") for kind in
                   ("int", "long", "double", "byte", "uint")]
        calls = "\n    ".join(call for _, call in cases)
        return "\n".join(helpers + [text for text, _ in cases]) + \
            f"\nint main() {{\n    {calls}\n    return 0;\n}}\n"


def run(saqut, path, flags):
    environment = dict(os.environ, SAQUT_WORKERS="1")
    try:
        done = subprocess.run([saqut, "run", *flags, path], capture_output=True, text=True,
                              timeout=20, env=environment)
    except subprocess.TimeoutExpired:
        return None
    return done.returncode, sorted(done.stdout.splitlines()), sorted(done.stderr.splitlines())


def versioned_loops(saqut, path):
    """How many functions of the optimized program hold a copy of a loop without checks."""
    done = subprocess.run([saqut, "ir", "-O3", path], capture_output=True, text=True, timeout=60)
    count, found = 0, False
    for line in (done.stdout + done.stderr).splitlines():
        if line.startswith("define "):
            found = "@sqt.f" in line
        elif found and ".unchecked" in line:
            count, found = count + 1, False
    return count


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    saqut, seed, seconds = sys.argv[1], int(sys.argv[2]), float(sys.argv[3])
    generator = Generator(seed, len(sys.argv) > 4 and sys.argv[4] == "all")
    directory = tempfile.mkdtemp(prefix=f"array_loop_fuzz.{seed}.", dir=".")
    end = time.time() + seconds
    programs = loops = panics = timeouts = bad = versioned = 0
    while time.time() < end and bad <= 5:
        path = f"{directory}/{programs}.sqt"
        with open(path, "w") as file:
            file.write(generator.program())
        plain, optimized = run(saqut, path, REFERENCE), run(saqut, path, ["-O3"])
        programs += 1
        if plain is None or optimized is None:
            if (plain is None) != (optimized is None):
                print("TIMEOUT DIFFERS", path)
                bad += 1
            timeouts += 1
            continue
        loops += CASES_PER_PROGRAM
        panics += sum("panic" in line for line in plain[2])
        versioned += versioned_loops(saqut, path)
        if any("error:" in line for line in plain[2]):
            print("COMPILE", path, plain[2][:2])
            bad += 1
        elif plain != optimized:
            print("DIFFERENT", path)
            bad += 1
        else:
            os.remove(path)
    if not os.listdir(directory):
        os.rmdir(directory)
    if versioned == 0:
        print("NO LOOP WAS VERSIONED")
        bad += 1
    print(f"seed {seed}: {programs} programs, {loops} loops, {versioned} functions versioned, "
          f"{panics} panics, {timeouts} timeouts, {bad} bad")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
