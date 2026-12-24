#!/usr/bin/env python3
"""Writes the Unicode tables of std/regex.sqt (between the BEGIN/END TABLES markers).

The data comes from this Python's `unicodedata`, so that `\\w`, `\\d`, `\\s` and case folding
agree with Python's `re` of the same Unicode version.
"""
import pathlib
import unicodedata

TARGET = pathlib.Path(__file__).resolve().parent.parent / "std" / "regex.sqt"
BEGIN = "// BEGIN TABLES (scripts/regex_tables.py)\n"
END = "// END TABLES\n"


def ranges(test):
    found = []
    for point in range(0x110000):
        if not test(chr(point)):
            continue
        if found and found[-1][1] == point - 1:
            found[-1][1] = point
        else:
            found.append([point, point])
    return [value for pair in found for value in pair]


def fold(point):
    """The simple case folding (CaseFolding.txt, statuses C and S)."""
    letter = chr(point)
    full = letter.casefold()
    if len(full) == 1:
        return ord(full)
    lower = letter.lower()
    return ord(lower) if len(lower) == 1 else point


def fold_runs():
    """[first, last, step, delta]: every `step`th point of the run folds to point + delta."""
    changed = [(p, fold(p) - p) for p in range(0x110000) if fold(p) != p]
    runs = []
    for point, delta in changed:
        run = runs[-1] if runs else None
        if run and run[3] == delta:
            step = point - run[1]
            if step in (1, 2) and (run[2] == step or run[0] == run[1]):
                run[1] = point
                run[2] = step
                continue
        runs.append([point, point, 1, delta])
    return [value for run in runs for value in run]


def function(name, comment, values):
    lines = [f"// {comment}", f"int[] {name}() {{", "    return ["]
    line = "       "
    for value in values:
        item = f" {value},"
        if len(line) + len(item) > 100:
            lines.append(line)
            line = "       "
        line += item
    lines.append(line.rstrip(","))
    lines += ["    ];", "}", ""]
    return "\n".join(lines)


def main():
    version = unicodedata.unidata_version
    parts = [
        f"// Unicode {version}. Pairs of first and last code point, sorted.\n",
        function("regexWordRanges", "`\\w`: letters, numbers and `_`.",
                 ranges(lambda c: c.isalnum() or c == "_")),
        function("regexDigitRanges", "`\\d`: decimal digits.", ranges(str.isdecimal)),
        function("regexSpaceRanges", "`\\s`: white space.", ranges(str.isspace)),
        function("regexFoldRuns", "Simple case folding: first, last, step, delta.", fold_runs()),
    ]
    text = TARGET.read_text()
    head, rest = text.split(BEGIN)
    tail = rest.split(END)[1]
    TARGET.write_text(head + BEGIN + "\n".join(parts) + END + tail)


if __name__ == "__main__":
    main()
