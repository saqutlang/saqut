"""Shared by the tests of help while typing: a server, one document, requests at a `|` mark."""
import os
import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import Server, uri_of  # noqa: E402

SAQUT = None


class TypingCase(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut lsp ")
        self.addCleanup(self.directory.cleanup)
        self.root = pathlib.Path(self.directory.name).resolve()
        self.server = Server(SAQUT)
        self.addCleanup(self.server.kill)
        self.count = 0

    def document(self, marked):
        """Opens `marked` without its one `|`; returns the uri and the position of the mark."""
        offset = marked.index("|")
        text = marked[:offset] + marked[offset + 1:]
        before = marked[:offset]
        line = before.count("\n")
        character = len(before[before.rfind("\n") + 1:].encode("utf-16-le")) // 2
        self.count += 1
        path = self.root / ("case%d.sqt" % self.count)
        path.write_text(text, encoding="utf-8")
        uri = uri_of(path)
        self.server.open(uri, text)
        self.server.wait_for(uri, lambda params: True)
        return uri, {"textDocument": {"uri": uri},
                     "position": {"line": line, "character": character}}

    def ask(self, method, marked, **extra):
        _, where = self.document(marked)
        where.update(extra)
        return self.server.request("textDocument/" + method, where)["result"]


def run():
    global SAQUT
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main()
