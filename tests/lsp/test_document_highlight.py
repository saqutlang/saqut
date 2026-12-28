#!/usr/bin/env python3
"""`saqut lsp`: textDocument/documentHighlight.
usage: python3 test_document_highlight.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case, at, slice_of

METHOD = "textDocument/documentHighlight"
TEXT = """// ğüş 😀
int main() {
    let toplam = 0;
    let ad = "😀"; toplam += 1;
    print(toplam);
    for (let i = 0; i < 3; i = i + 1) {
        let toplam = i;
        print(toplam);
    }
    return toplam;
}
"""


class HighlightTest(Case):
    def highlights(self, uri, position):
        return self.ask(METHOD, uri, position=position)

    def test_reads_and_writes(self):
        uri = self.open("a.sqt", TEXT)
        found = self.highlights(uri, at(TEXT, "toplam"))
        self.assertEqual([slice_of(TEXT, h["range"]) for h in found], ["toplam"] * 4)
        self.assertEqual([h["kind"] for h in found], [3, 3, 2, 2])
        # the column is counted in UTF-16 units: the emoji before it is two
        self.assertEqual(found[1]["range"]["start"], {"line": 3, "character": 19})

    def test_shadowed_name_is_separate(self):
        uri = self.open("a.sqt", TEXT)
        found = self.highlights(uri, at(TEXT, "toplam = i"))
        self.assertEqual([h["range"]["start"]["line"] for h in found], [6, 7])

    def test_nothing_under_the_cursor(self):
        uri = self.open("a.sqt", TEXT)
        self.assertEqual(self.highlights(uri, at(TEXT, "// ğ")), [])
        self.assertEqual(self.highlights(uri, {"line": 999, "character": 999}), [])

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            uri = self.open("b%d.sqt" % number, text)
            self.highlights(uri, {"line": 0, "character": 4})
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
