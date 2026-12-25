#!/usr/bin/env python3
"""`extern` blocks in `saqut lsp`: hover, completion, signature help and the outline. `|` in a
program is the cursor. No library is opened.
usage: python3 test_extern.py <path-to-saqut> [unittest args]"""
import os
import pathlib
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import Server, uri_of  # noqa: E402

SAQUT = None

HEAD = '''extern "libnothing.so" {
    handle Box close(box) { probe_close(box); }
    // Opens one.
    Box probe_open(tag : int);
    borrowed Box probe_borrow();
    void probe_close(closes box : Box);
    void probe_sizes(data : byte[], out length : c_ulong);
    // A rectangle.
    struct Rect {
        x : f32;
        w : u16;
    }
    struct Event(64) {
        type : uint at 0;
        name : opt<string> at 8;
    }
    void probe_grow(out rect : Rect);
    Event probe_event();
}
extern optional "libnothing.so" as extra {
    int probe_extra();
}
'''


class ExternTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut ffi ")
        self.addCleanup(self.directory.cleanup)
        self.server = Server(SAQUT)
        self.addCleanup(self.server.kill)
        self.count = 0

    def ask(self, method, line):
        """The answer at the cursor of `line`, a statement of `main`."""
        marked = HEAD + "int main() {\n    let box : Box = probe_open(1);\n    " + line + \
            "\n    return 0;\n}\n"
        self.count += 1
        offset = marked.index("|")
        text = marked[:offset] + marked[offset + 1:]
        path = pathlib.Path(self.directory.name, "e%d.sqt" % self.count)
        path.write_text(text, encoding="utf-8")
        uri = uri_of(path)
        self.server.open(uri, text)
        before = text[:offset]
        return self.server.request("textDocument/" + method, {
            "textDocument": {"uri": uri}, "position": {
                "line": before.count("\n"),
                "character": len(before[before.rfind("\n") + 1:])}})["result"]

    def labels(self, line):
        result = self.ask("completion", line)
        items = result["items"] if isinstance(result, dict) else result
        return [item["label"] for item in items]

    def hover(self, line):
        result = self.ask("hover", line)
        return result["contents"]["value"] if result else ""

    def test_hover_of_a_function(self):
        value = self.hover("let other : Box = probe_|open(2);")
        self.assertIn("Box probe_open(tag : int)", value)
        self.assertIn("Opens one.", value)

    def test_hover_of_a_handle_type(self):
        self.assertIn("handle Box", self.hover("let other : B|ox = probe_open(2);"))

    def test_hover_of_close(self):
        self.assertIn("void close()", self.hover("box.cl|ose();"))

    def test_hover_of_load(self):
        self.assertIn("Result<void> load()", self.hover("extra.lo|ad() catch e { };"))

    def test_hover_of_a_borrowed_result(self):
        self.assertIn("borrowed Box probe_borrow()", self.hover("let other : Box = probe_bor|row();"))

    def test_hover_of_a_struct_of_a_block(self):
        value = self.hover("let rect : Re|ct = {x = 1.0, w = 2};")
        self.assertIn("struct Rect", value)
        self.assertIn("A rectangle.", value)

    def test_hover_of_a_sized_struct(self):
        self.assertIn("struct Event(64)", self.hover("let event : Eve|nt = probe_event();"))

    def test_hover_of_a_field_says_what_c_holds(self):
        rect = "let rect : Rect = {x = 1.0, w = 2};\n    "
        self.assertIn("Rect.w : u16", self.hover(rect + "let wide : int = rect.w|;"))
        self.assertIn("Event.name : opt<string> at 8",
                      self.hover("let name : opt<string> = probe_event().na|me;"))

    def test_a_struct_offers_its_fields(self):
        rect = "let rect : Rect = {x = 1.0, w = 2};\n    "
        self.assertEqual(sorted(self.labels(rect + "rect.|")), ["w", "x"])

    def test_a_struct_literal_offers_the_fields(self):
        self.assertEqual(sorted(self.labels("let rect : Rect = {x = 1.0, |};")), ["w", "x"])

    def test_functions_are_offered(self):
        labels = self.labels("probe_|")
        for name in ["probe_open", "probe_close", "probe_sizes", "probe_extra"]:
            self.assertIn(name, labels)

    def test_a_handle_offers_close_and_no_field(self):
        self.assertEqual(self.labels("box.|"), ["close"])

    def test_an_optional_block_offers_load(self):
        self.assertEqual(self.labels("extra.|"), ["load"])

    def test_signature_help_shows_out(self):
        result = self.ask("signatureHelp", "probe_sizes([], |);")
        self.assertEqual(result["signatures"][0]["label"],
                         "void probe_sizes(data : byte[], out length : c_ulong)")
        self.assertEqual(result["activeParameter"], 1)

    def test_outline(self):
        path = pathlib.Path(self.directory.name, "outline.sqt")
        path.write_text(HEAD, encoding="utf-8")
        self.server.open(uri_of(path), HEAD)
        names = [symbol["name"] for symbol in self.server.request(
            "textDocument/documentSymbol", {"textDocument": {"uri": uri_of(path)}})["result"]]
        self.assertEqual(names, ["Box", "probe_open", "probe_borrow", "probe_close", "probe_sizes",
                                 "Rect", "Event", "probe_grow", "probe_event", "probe_extra"])


if __name__ == "__main__":
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main()
