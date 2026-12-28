#!/usr/bin/env python3
"""`saqut lsp`: workspace/symbol.
usage: python3 test_workspace_symbol.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case

LIBRARY = """// ğ 😀
export class Sayac {
    public toplam : int;
    public void arttir() { this.toplam += 1; }
}
export enum Renk { Kirmizi, Yesil }
const int_siniri = 3;
"""


class WorkspaceSymbolTest(Case):
    def symbols(self, query):
        found = self.ask("workspace/symbol", query=query)
        return sorted((s["name"], s["kind"], s.get("containerName", ""),
                       s["location"]["uri"].rsplit("/", 1)[1]) for s in found)

    def test_files_that_are_not_open(self):
        self.write("lib/sayac.sqt", LIBRARY)
        self.assertEqual(self.symbols("sayac"), [("Sayac", 5, "", "sayac.sqt")])
        self.assertEqual(self.symbols("arr"), [("arttir", 6, "Sayac", "sayac.sqt")])
        self.assertEqual(self.symbols("Kir"), [("Kirmizi", 22, "Renk", "sayac.sqt")])
        self.assertEqual(self.symbols("zzz"), [])
        self.assertEqual(len(self.symbols("")), 7)

    def test_editor_text_and_changes(self):
        uri = self.open("a.sqt", "int eski() { return 1; }\n")
        self.assertEqual([s[0] for s in self.symbols("eski")], ["eski"])
        self.server.change(uri, 2, "int yeni() { return 1; }\n")
        self.assertEqual(self.symbols("eski"), [])
        self.assertEqual([s[0] for s in self.symbols("yeni")], ["yeni"])

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            self.write("b%d.sqt" % number, text)
        self.symbols("")
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
