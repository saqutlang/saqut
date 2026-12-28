#!/usr/bin/env python3
"""`saqut lsp`: textDocument/rangeFormatting.
usage: python3 test_range_formatting.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case

TEXT = """int   main() {
let  g="😀";  // not
        let b=1;
  return   b;
}
"""


def apply(text, edits):
    lines = text.splitlines(True)

    def offset(position):
        before = sum(len(line) for line in lines[:position["line"]])
        line = lines[position["line"]] if position["line"] < len(lines) else ""
        units = line.encode("utf-16-le")[:position["character"] * 2]
        return before + len(units.decode("utf-16-le"))

    for edit in sorted(edits, key=lambda e: -offset(e["range"]["start"])):
        start, end = offset(edit["range"]["start"]), offset(edit["range"]["end"])
        text = text[:start] + edit["newText"] + text[end:]
    return text


class RangeFormattingTest(Case):
    def format(self, text, first, last, name="a.sqt", character=1):
        uri = self.open(name, text)
        return self.ask("textDocument/rangeFormatting", uri, options={}, range={
            "start": {"line": first, "character": 0},
            "end": {"line": last, "character": character}})

    def test_only_the_selected_lines(self):
        edits = self.format(TEXT, 1, 2)
        self.assertEqual(apply(TEXT, edits), 'int   main() {\n    let g = "😀"; // not\n'
                         '    let b = 1;\n  return   b;\n}\n')

    def test_a_selection_ending_at_column_zero(self):
        edits = self.format(TEXT, 2, 3, character=0)
        self.assertEqual(apply(TEXT, edits).split("\n")[3], "  return   b;")

    def test_everything_is_what_fmt_writes(self):
        uri = self.open("b.sqt", TEXT)
        whole = self.ask("textDocument/formatting", uri, options={})
        self.assertEqual(apply(TEXT, self.format(TEXT, 0, 5)), whole[0]["newText"])

    def test_windows_line_ends_stay(self):
        text = TEXT.replace("\n", "\r\n")
        result = apply(text, self.format(text, 0, 5))
        self.assertNotIn("\n", result.replace("\r\n", ""))
        self.assertIn("    let b = 1;\r\n", result)

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            self.format(text, 0, 3, "c%d.sqt" % number)
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
