#!/usr/bin/env python3
"""`saqut lsp`: textDocument/inlayHint.
usage: python3 test_inlay_hints.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case

TEXT = """class Point {
    public x : int;
    Point(start : int) { this.x = start; }
    public void shift(dx : int, dy : int) { this.x += dx + dy; }
}
int area(width : int, height : int) { return width * height; }
void all(...values : int[]) { print(values.length); }
Result<int> load() { return Error("no"); }
int main() {
    let width = 2;
    let p = new Point(1);
    p.shift(width, 3);
    print(area(width, 4));
    all(1, 2);
    let list : int[] = [];
    list.push(5);
    let g = "😀"; let n = load() catch e { yield 0; };
    return n;
}
"""


class InlayHintTest(Case):
    def hints(self, uri, first=0, last=100):
        found = self.ask("textDocument/inlayHint", uri, range={
            "start": {"line": first, "character": 0}, "end": {"line": last, "character": 0}})
        return [(h["position"]["line"], h["position"]["character"], h["label"]) for h in found]

    def test_names_and_types(self):
        uri = self.open("a.sqt", TEXT)
        line = TEXT.split("\n")[16]
        units = lambda needle: len(line[:line.index(needle) + len(needle)].encode("utf-16-le")) // 2
        self.assertEqual(sorted(self.hints(uri)), [
            (9, 13, ": int"), (10, 9, ": Point"), (10, 22, "start:"),
            (11, 12, "dx:"), (11, 19, "dy:"), (12, 22, 'height:'), (13, 8, "...values:"),
            (16, units("let g"), ": string"), (16, units("let n"), ": int"),
            (16, units("catch e"), ": Error"),
        ])
        # `width` passed as `width` needs no hint, `dx:` does
        self.assertNotIn("width:", [h[2] for h in self.hints(uri)])

    def test_range(self):
        uri = self.open("a.sqt", TEXT)
        self.assertEqual([h[2] for h in self.hints(uri, 12, 13)], ["height:"])

    def test_broken_files(self):
        for number, text in enumerate(BROKEN + ["int f(a : int) {} int main() { f(1, 2, 3); }"]):
            self.hints(self.open("b%d.sqt" % number, text))
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
