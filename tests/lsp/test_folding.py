#!/usr/bin/env python3
"""`saqut lsp`: textDocument/foldingRange.
usage: python3 test_folding.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case

TEXT = """// bir ğ 😀
// iki
import { abs } from "math";
import { max } from "math";

/* uzun
   açıklama */
int main() {
    let a = [
        1,
        2,
    ];
    if (a.length > 0) {
        print("{");
    }
    return 0;
}
"""


class FoldingTest(Case):
    def folds(self, text, name="a.sqt"):
        uri = self.open(name, text)
        return sorted((f["startLine"], f["endLine"], f.get("kind", ""))
                      for f in self.ask("textDocument/foldingRange", uri))

    def test_ranges(self):
        self.assertEqual(self.folds(TEXT),
                         [(0, 1, "comment"), (2, 3, "imports"), (5, 6, "comment"),
                          (7, 15, ""), (8, 10, ""), (12, 13, "")])

    def test_unclosed_bracket(self):
        self.assertEqual(self.folds("int main() {\n    f(\n    {\n    x;\n    }\n"), [(2, 3, "")])

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            self.folds(text, "b%d.sqt" % number)
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
