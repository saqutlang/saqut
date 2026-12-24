#!/usr/bin/env python3
"""`saqut lsp`: the hover on the conversions between bytes and strings.
usage: python3 test_references.py <path-to-saqut> [unittest args]"""
import os
import pathlib
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import Server, uri_of  # noqa: E402

SAQUT = None

def position_of(text, offset):
    before = text[:offset]
    line = before[before.rfind("\n") + 1:]
    return {"line": before.count("\n"), "character": len(line.encode("utf-16-le")) // 2}


class Case(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut ref ığ ")
        self.addCleanup(self.directory.cleanup)
        self.root = pathlib.Path(self.directory.name).resolve()
        params = {"workspaceFolders": [{"uri": uri_of(self.root), "name": "w"}]}
        self.server = Server(SAQUT, params=params)
        self.addCleanup(self.server.kill)

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, "utf-8")
        return path

    def open(self, name, text, saved=True):
        path = self.write(name, text) if saved else self.root / name
        self.server.open(uri_of(path), text)
        return uri_of(path)

    def references(self, uri, text, offset, declaration=True):
        """[(file name, line)] in the order of the answer."""
        reply = self.server.request("textDocument/references", {
            "textDocument": {"uri": uri}, "position": position_of(text, offset),
            "context": {"includeDeclaration": declaration}})["result"] or []
        prefix = uri_of(self.root) + "/"
        return [(r["uri"].replace(prefix, ""), r["range"]["start"]["line"]) for r in reply]


CONVERSIONS = """import { decode } from "utf8";

int main() {
    let text : string = "a";
    let bytes : byte[] = text as byte[];
    let back : string = bytes as string;
    let points : uint[] = text as uint[];
    let number : string = 5 as string;
    let nested : string = (text as byte[]) as string;
    return back.length + points.length + number.length + nested.length;
}
"""


class ConversionHoverTest(Case):
    def hover(self, uri, offset):
        reply = self.server.request("textDocument/hover", {
            "textDocument": {"uri": uri}, "position": position_of(CONVERSIONS, offset)})
        self.assertIn("result", reply, reply)
        reply = reply["result"]
        return reply["contents"]["value"] if reply else None

    def test_bytes_and_strings(self):
        uri = self.open("a.sqt", CONVERSIONS)
        for needle, kind, shift in (("as byte[];", "string as byte[]", 0),
                                    ("as byte[];", "string as byte[]", 4),
                                    ("as string;\n    let points", "byte[] as string", 1),
                                    ("as string;\n    return", "byte[] as string", 4),
                                    ("as byte[])", "string as byte[]", 0)):
            value = self.hover(uri, CONVERSIONS.index(needle) + shift)
            self.assertIn(kind, value or "", needle)
            self.assertIn("UTF-8", value)
            self.assertIn("utf8.decode", value)
            self.assertIn("checks them", value)

    def test_other_places_say_nothing_of_it(self):
        uri = self.open("a.sqt", CONVERSIONS)
        for needle in ("as uint[]", "as string;\n    let nested", "text as byte[];", " = text"):
            self.assertNotIn("utf8", self.hover(uri, CONVERSIONS.index(needle)) or "", needle)


if __name__ == "__main__":
    SAQUT = os.path.realpath(sys.argv.pop(1))
    unittest.main()
