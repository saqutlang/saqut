#!/usr/bin/env python3
"""`saqut lsp`: textDocument/semanticTokens.
usage: python3 test_semantic_tokens.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case

TEXT = """enum Renk { Kirmizi }
const sinir : int = 3;
class Sayac<T> {
    public deger : T;
    Sayac(ilk : T) { this.deger = ilk; }
    public T al() { return this.deger; }
}
int main() {
    let r = Renk.Kirmizi; // 😀
    let g = "😀😀"; let s = new Sayac<int>(sinir);
    print(s.al() + s.deger);
    return 0;
}
"""


class SemanticTokenTest(Case):
    def tokens(self, uri, text, method="full", **params):
        data = self.ask("textDocument/semanticTokens/" + method, uri, **params)["data"]
        legend = self.server.capabilities["semanticTokensProvider"]["legend"]
        lines = text.split("\n")
        line = character = 0
        result = []
        for i in range(0, len(data), 5):
            dline, dchar, length, kind, modifiers = data[i:i + 5]
            line += dline
            character = dchar if dline else character + dchar
            units = lines[line].encode("utf-16-le")
            word = units[character * 2:(character + length) * 2].decode("utf-16-le")
            names = [m for n, m in enumerate(legend["tokenModifiers"]) if modifiers >> n & 1]
            result.append((line, word, legend["tokenTypes"][kind], tuple(names)))
        return result

    def test_kinds(self):
        uri = self.open("a.sqt", TEXT)
        found = self.tokens(uri, TEXT)
        for expected in [(0, "Renk", "enum", ("declaration",)),
                         (0, "Kirmizi", "enumMember", ("declaration",)),
                         (1, "sinir", "variable", ("declaration", "readonly")),
                         (2, "Sayac", "class", ("declaration",)),
                         (2, "T", "typeParameter", ("declaration",)),
                         (3, "deger", "property", ("declaration",)),
                         (4, "ilk", "parameter", ("declaration",)),
                         (5, "al", "method", ("declaration",)),
                         (8, "Kirmizi", "enumMember", ()),
                         (9, "sinir", "variable", ("readonly",)),
                         (9, "Sayac", "class", ()),
                         (10, "al", "method", ()),
                         (10, "deger", "property", ())]:
            self.assertIn(expected, found)
        self.assertNotIn("print", [t[1] for t in found])
        self.assertNotIn("this", [t[1] for t in found])

    def test_range(self):
        uri = self.open("a.sqt", TEXT)
        found = self.tokens(uri, TEXT, "range", range={
            "start": {"line": 10, "character": 0}, "end": {"line": 11, "character": 0}})
        self.assertEqual({t[0] for t in found}, {10})

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            self.tokens(self.open("b%d.sqt" % number, text), text)
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
