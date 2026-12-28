"""What the tests of the editor features share: a workspace in a temporary folder, one server, and
positions counted the protocol's way (UTF-16)."""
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


def at(text, needle, occurrence=0, shift=0):
    """The position of the `occurrence`th `needle`, `shift` characters into it."""
    offset = -1
    for _ in range(occurrence + 1):
        offset = text.index(needle, offset + 1)
    return position_of(text, offset + shift)


def slice_of(text, rng):
    """The source a protocol range covers."""
    lines = text.split("\n")

    def offset(position):
        line = lines[position["line"]]
        units = line.encode("utf-16-le")[:position["character"] * 2]
        return sum(len(part) + 1 for part in lines[:position["line"]]) + len(
            units.decode("utf-16-le"))

    return text[offset(rng["start"]):offset(rng["end"])]


class Case(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut ozellik ığ ")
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

    def open(self, name, text):
        uri = uri_of(self.write(name, text))
        self.server.open(uri, text)
        return uri

    def ask(self, method, uri=None, **params):
        if uri is not None:
            params["textDocument"] = {"uri": uri}
        reply = self.server.request(method, params)
        self.assertNotIn("error", reply, reply)
        return reply["result"]


BROKEN = ["", "\n", "{", "}", "int main() {", "class A extends {", "let x = ;\n\"açık",
          "/* açık", "import { } from \"", "int main() { f(1, ", "enum E { A, } x.",
          "😀 ğ = 1;\n", "int main() { " + "(" * 2000]


def main():
    global SAQUT
    SAQUT = os.path.abspath(sys.argv[1])
    sys.modules["feature_case"].SAQUT = SAQUT
    unittest.main(module="__main__", argv=[sys.argv[0]] + sys.argv[2:])
