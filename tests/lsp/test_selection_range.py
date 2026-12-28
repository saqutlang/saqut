#!/usr/bin/env python3
"""`saqut lsp`: textDocument/selectionRange.
usage: python3 test_selection_range.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case, at, slice_of

TEXT = """// 😀
int main() {
    let gus = 1 + topla(2, 3);
    return 0;
}
"""


class SelectionRangeTest(Case):
    def chain(self, uri, position):
        found = self.ask("textDocument/selectionRange", uri, positions=[position])
        node, result = found[0], []
        while node:
            result.append(node["range"])
            node = node.get("parent")
        return result

    def test_grows_from_the_word(self):
        uri = self.open("a.sqt", TEXT)
        texts = [slice_of(TEXT, r) for r in self.chain(uri, at(TEXT, "topla", shift=2))]
        self.assertEqual(texts[:3], ["topla", "topla(2, 3)", "1 + topla(2, 3)"])
        self.assertEqual(texts[-1], TEXT)
        self.assertEqual(len(texts), len(set(texts)))

    def test_each_range_holds_the_one_before(self):
        uri = self.open("a.sqt", TEXT)
        key = lambda p: (p["line"], p["character"])
        for offset in range(0, len(TEXT), 3):
            ranges = self.chain(uri, feature_case.position_of(TEXT, offset))
            for inner, outer in zip(ranges, ranges[1:]):
                self.assertLessEqual(key(outer["start"]), key(inner["start"]))
                self.assertGreaterEqual(key(outer["end"]), key(inner["end"]))

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            uri = self.open("b%d.sqt" % number, text)
            self.assertTrue(self.chain(uri, {"line": 0, "character": 5}))
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
