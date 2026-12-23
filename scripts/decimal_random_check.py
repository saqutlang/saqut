#!/usr/bin/env python3
"""Random `dec` values against an independent model (Python integers and fractions): arithmetic,
comparisons, conversions, text in both directions.

usage: scripts/decimal_random_check.py path/to/saqut [--cases N] [--seed S]
The generated .hir programs run under `run` (-O0, -O3, --debug) and as AOT executables.
"""
import argparse
import math
import random
import re
import struct
import subprocess
import sys
import tempfile
from decimal import Decimal
from fractions import Fraction
from pathlib import Path

ONE = 10**18
MAX = 2**127 - 1
MIN = -(2**127)


def text(raw):
    whole, fraction = divmod(abs(raw), ONE)
    out = ("-" if raw < 0 else "") + str(whole)
    if fraction:
        out += "." + str(fraction).zfill(18).rstrip("0")
    return out


def toward_zero(a, b):
    quotient = abs(a) // abs(b)
    return quotient if (a < 0) == (b < 0) else -quotient


def parse(source):
    if not re.fullmatch(r"-?([0-9]+(\.[0-9]*)?|\.[0-9]+)", source):
        return None
    whole, _, fraction = source.lstrip("-").partition(".")
    if len(fraction) > 18:
        return None
    raw = int(whole or 0) * ONE + int(fraction.ljust(18, "0"))
    raw = -raw if source.startswith("-") else raw
    return raw if MIN <= raw <= MAX else None


def written(double):
    """The number `double as string` writes: the shortest digits that read back (std::to_chars);
    an integral value is written out exactly when that is not longer."""
    shortest = Decimal(repr(double))
    if double and double == int(double):
        digits = "".join(map(str, shortest.as_tuple().digits)).rstrip("0")
        scientific = len(digits) + (len(digits) > 1) + 2 + max(2, len(str(shortest.adjusted())))
        if len(str(abs(int(double)))) <= scientific:
            return Fraction(int(double))
    return Fraction(shortest)


def random_raw(rng):
    kind = rng.randrange(8)
    if kind == 0:
        return rng.choice([0, 1, -1, ONE, -ONE, MAX, MIN, MAX - 1, MIN + 1])
    if kind == 1:  # whole numbers and powers of ten
        return rng.choice([1, -1]) * 10 ** rng.randrange(39)
    if kind == 2:  # short fractions (trailing zeros)
        return rng.randrange(-10**6, 10**6) * 10 ** rng.randrange(19)
    raw = rng.getrandbits(rng.randrange(1, 128))
    return -raw if rng.random() < 0.5 else raw


def random_text(rng):
    if rng.random() < 0.6:
        source = text(random_raw(rng))
        if rng.random() < 0.3:  # damage it
            at = rng.randrange(len(source) + 1)
            source = source[:at] + rng.choice("0123456789.-+_ ex") + source[at:]
        return source
    return "".join(rng.choice("0123456789012345678901234567890.-") for _ in range(rng.randrange(45)))


def case(rng, index):
    """One case: (statements, variables, expected output lines)."""
    body, variables, expected = [], [], []
    a, b = random_raw(rng), random_raw(rng)
    n = f"{index}"

    def show(value, result):
        body.append(f"  call void @show(dec {value})")
        expected.append(text(result))

    operations = [("add", a + b), ("sub", a - b), ("mul", toward_zero(a * b, ONE))]
    if b:
        operations.append(("div", toward_zero(a * ONE, b)))
        rest = abs(a) % abs(b)
        operations.append(("rem", rest if a >= 0 else -rest))
    for name, result in operations:
        if MIN <= result <= MAX:
            # operands cross a call, so nothing is folded away
            body.append(f"  %{name}{n} = call dec @{name}(dec {text(a)}, dec {text(b)})")
            show(f"%{name}{n}", result)
    for name, result in [("lt", a < b), ("eq", a == b), ("ge", a >= b)]:
        body.append(f"  %{name}{n} = {name} dec {text(a)}, {text(b)}")
        body.append(f"  call void @print_bool(bool %{name}{n})")
        expected.append(str(result).lower())
    whole = toward_zero(a, ONE)
    body.append(f"  %l{n} = call i64 @to_i64(dec {text(a)})")
    body.append(f"  call void @print_i64(i64 %l{n})")
    expected.append(str(min(max(whole, -(2**63)), 2**63 - 1)))
    body.append(f"  %u{n} = call u64 @to_u64(dec {text(a)})")
    body.append(f"  call void @print_u64(u64 %u{n})")
    expected.append(str(min(max(whole, 0), 2**64 - 1)))
    body.append(f"  %f{n} = call f64 @to_f64(dec {text(a)})")
    body.append(f"  call void @print_f64(f64 %f{n})")
    expected.append("%.17g" % float(Fraction(a, ONE)))
    signed = rng.randrange(-(2**63), 2**63)
    unsigned = rng.randrange(2**64)
    body.append(f"  %s{n} = call dec @from_i64(i64 {signed})")
    show(f"%s{n}", signed * ONE)
    body.append(f"  %t{n} = call dec @from_u64(u64 {unsigned})")
    show(f"%t{n}", unsigned * ONE)
    while True:
        double = struct.unpack("d", struct.pack("Q", rng.getrandbits(64)))[0]
        if rng.random() < 0.8:
            double = math.ldexp(rng.random() - 0.5, rng.randrange(-70, 68))
        if math.isfinite(double) and abs(written(double)) * ONE <= MAX:
            break
    exact = written(double) * ONE
    body.append(f"  %d{n} = call dec @from_f64(f64 {double!r})")
    show(f"%d{n}", toward_zero(exact.numerator, exact.denominator))
    source = random_text(rng)
    variables.append(f'  var string $s{n} = "{source}"')
    body.append(f"  call void @parse(string $s{n})")
    result = parse(source)
    expected += [str(result is not None).lower(), text(result or 0)]
    return body, variables, expected


HEADER = """extern void @print_i64(i64)
extern void @print_u64(u64)
extern void @print_f64(f64)
extern void @print_bool(bool)
extern void @print_str(string)

func void @show(dec %v) {
  %s = call_runtime string @rt_dec_to_string(dec %v)
  call void @print_str(string %s)
  release string %s
  ret void
}

func void @parse(string %text) {
  var dec $value = 77
  %r = var_ref dec $value
  %ok = call_runtime bool @rt_string_to_dec(string %text, stackref<dec> %r)
  call void @print_bool(bool %ok)
  call void @show(dec $value)
  ret void
}
"""


def helpers():
    out = ""
    for name in ["add", "sub", "mul", "div", "rem"]:
        out += f"\nfunc dec @{name}(dec %a, dec %b) {{\n  %r = {name} dec %a, %b\n  ret dec %r\n}}\n"
    for kind in ["i64", "u64", "f64"]:
        out += f"\nfunc {kind} @to_{kind}(dec %x) {{\n  %r = conv dec %x to {kind}\n  ret {kind} %r\n}}\n"
        out += f"\nfunc dec @from_{kind}({kind} %x) {{\n  %r = conv {kind} %x to dec\n  ret dec %r\n}}\n"
    return out


def main():
    arguments = argparse.ArgumentParser()
    arguments.add_argument("saqut")
    arguments.add_argument("--cases", type=int, default=3000)
    arguments.add_argument("--seed", type=int, default=1)
    options = arguments.parse_args()
    rng = random.Random(options.seed)
    saqut = str(Path(options.saqut).resolve())
    total = failures = 0
    with tempfile.TemporaryDirectory() as directory:
        for first in range(0, options.cases, 100):
            functions, calls, expected = "", "", []
            for index in range(first, min(first + 100, options.cases)):
                body, variables, lines = case(rng, index)
                functions += f"\nfunc void @case{index}() {{\n" + "\n".join(variables + body)
                functions += "\n  ret void\n}\n"
                calls += f"  call void @case{index}()\n"
                expected += lines
            program = Path(directory) / "random.hir"
            program.write_text(
                HEADER + helpers() + functions + "\nfunc i64 @main() {\n" + calls + "  ret i64 0\n}\n"
            )
            binary = str(Path(directory) / "random")
            runs = [[saqut, "run", str(program), *flags] for flags in (["-O0"], ["-O3"], ["--debug"])]
            if first % 500 == 0:
                subprocess.run([saqut, "build", str(program), "-o", binary], check=True)
                runs.append([binary])
            for run in runs:
                done = subprocess.run(run, capture_output=True, text=True, timeout=600)
                got = done.stdout.split("\n")[:-1]
                total += len(expected)
                wrong = [i for i, (x, y) in enumerate(zip(expected, got)) if x != y]
                if done.returncode != 0 or len(got) != len(expected) or wrong:
                    failures += 1
                    where = wrong[0] if wrong else min(len(got), len(expected))
                    print(
                        f"FAIL cases {first}.. {run[1:]}: exit {done.returncode}, line {where}: "
                        f"expected {expected[where:where + 1]}, got {got[where:where + 1]} "
                        f"{done.stderr[:300]}"
                    )
    print(f"decimal random check: {options.cases} cases, {total} lines compared, {failures} failed runs")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
