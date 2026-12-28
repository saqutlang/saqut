#!/usr/bin/env python3
"""`saqut lsp`: textDocument/documentLink.
usage: python3 test_document_link.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case, slice_of

TEXT = """// 😀
import { abs } from "math";
import { f } from "alt/ğ 😀.sqt";
import { g } from "yok.sqt";
int main() { f(); return abs(0); }
"""


class DocumentLinkTest(Case):
    def test_paths_of_imports(self):
        library = self.write("alt/ğ 😀.sqt", "export void f() {}\n")
        uri = self.open("a.sqt", TEXT)
        found = self.ask("textDocument/documentLink", uri)
        links = sorted((slice_of(TEXT, l["range"]), l["target"]) for l in found)
        self.assertEqual(links, [("alt/ğ 😀.sqt", feature_case.uri_of(library)),
                                 ("math", "saqut-std:/math.sqt")])

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            self.ask("textDocument/documentLink", self.open("b%d.sqt" % number, text))
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
