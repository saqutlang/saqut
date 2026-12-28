#!/usr/bin/env python3
"""`saqut lsp`: the call hierarchy.
usage: python3 test_call_hierarchy.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case, at

LIBRARY = """export int leaf(x : int) { return x; }
export int middle() { return leaf(1) + leaf(2); }
export class Box {
    Box() { print(leaf(3)); }
    public int open() { return middle(); }
}
"""
MAIN = """import { leaf, middle, Box } from "lib.sqt";
int main() {
    let g = "😀"; let b = new Box();
    return b.open() + leaf(middle());
}
"""


class CallHierarchyTest(Case):
    def prepare(self, uri, text, needle, occurrence=0):
        return self.ask("textDocument/prepareCallHierarchy", uri,
                        position=at(text, needle, occurrence))

    def incoming(self, item):
        return sorted((c["from"]["name"], len(c["fromRanges"]))
                      for c in self.ask("callHierarchy/incomingCalls", item=item))

    def outgoing(self, item):
        return sorted((c["to"]["name"], len(c["fromRanges"]))
                      for c in self.ask("callHierarchy/outgoingCalls", item=item))

    def test_both_directions_across_files(self):
        library = self.write("lib.sqt", LIBRARY)
        main = self.open("main.sqt", MAIN)
        leaf = self.prepare(main, MAIN, "leaf(")[0]
        self.assertEqual(leaf["name"], "leaf")
        self.assertEqual(leaf["uri"], feature_case.uri_of(library))
        self.assertEqual(self.incoming(leaf), [("Box", 1), ("main", 1), ("middle", 2)])
        entry = self.prepare(main, MAIN, "main()")[0]
        self.assertEqual(self.outgoing(entry),
                         [("Box", 1), ("leaf", 1), ("middle", 1), ("open", 1)])
        # an item of a file that is not open is followed further
        middle = [c["to"] for c in self.ask("callHierarchy/outgoingCalls", item=entry)
                  if c["to"]["name"] == "middle"][0]
        self.assertEqual(self.outgoing(middle), [("leaf", 2)])

    def test_nothing_to_prepare(self):
        uri = self.open("a.sqt", "int main() { let a = 1; return a; }\n")
        self.assertIsNone(self.prepare(uri, "int main() { let a = 1; return a; }\n", "a ="))

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            uri = self.open("b%d.sqt" % number, text)
            self.ask("textDocument/prepareCallHierarchy", uri,
                     position={"line": 0, "character": 5})
        item = {"name": "x", "uri": "file:///yok.sqt", "data": {"file": "/yok.sqt", "offset": 99}}
        for method in ("callHierarchy/incomingCalls", "callHierarchy/outgoingCalls"):
            self.ask(method, item=item)
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
