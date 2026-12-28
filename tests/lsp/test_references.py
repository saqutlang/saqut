#!/usr/bin/env python3
"""`saqut lsp`: find references across the files of the project, and the hover on the conversions
between bytes and strings.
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

SHAPES = """export struct Shape {
    side : int;
}

export int area(shape : Shape) {
    return shape.side * shape.side;
}

export Shape unit() {
    let one : Shape = {side = 1};
    return one;
}

export class Counter {
    public total : int;
    Counter() {
        this.total = 0;
    }
    public void add() {
        this.total += 1;
    }
}
"""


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


class ReferencesTest(Case):
    def test_importers_are_found(self):
        uri = self.open("shapes.sqt", SHAPES)
        self.write("main.sqt", 'import { Shape, area as size } from "shapes.sqt";\n'
                   "int main() {\n    let s : Shape = {side = 2};\n"
                   "    return size(s) + size(s);\n}\n")
        self.write("deep/other.sqt", 'import { area, unit } from "../shapes.sqt";\n'
                   "export int twice() { return area(unit()) * 2; }\n")
        self.write("unrelated.sqt", "int area() { return 1; }\nint f() { return area(); }\n")
        found = self.references(uri, SHAPES, SHAPES.index("area"))
        self.assertEqual(found[0], ("shapes.sqt", 4))
        self.assertEqual(sorted(found[1:]), [("deep/other.sqt", 0), ("deep/other.sqt", 1),
                                             ("main.sqt", 0), ("main.sqt", 0),
                                             ("main.sqt", 3), ("main.sqt", 3)])  # and the alias
        without = self.references(uri, SHAPES, SHAPES.index("area"), declaration=False)
        self.assertEqual(without, found[1:])

    def test_a_folder_added_later_is_searched(self):
        self.assertTrue(self.server.capabilities["workspace"]["workspaceFolders"]
                        ["changeNotifications"])
        extra = tempfile.TemporaryDirectory(prefix="saqut ikinci ş ")
        self.addCleanup(extra.cleanup)
        other = pathlib.Path(extra.name).resolve() / "far.sqt"
        uri = self.open("shapes.sqt", SHAPES)
        other.write_text('import { unit } from "%s";\nint f() { return unit().side; }\n'
                         % os.path.relpath(self.root / "shapes.sqt", other.parent), "utf-8")

        def files():
            return {name for name, _ in self.references(uri, SHAPES, SHAPES.index("unit"))}

        def folders(added, removed):
            entry = [{"uri": uri_of(other.parent), "name": "x"}]
            self.server.notify("workspace/didChangeWorkspaceFolders", {"event": {
                "added": entry if added else [], "removed": entry if removed else []}})

        self.assertEqual(files(), {"shapes.sqt"})
        folders(True, False)
        self.assertIn(uri_of(other), files())
        folders(False, True)
        self.assertEqual(files(), {"shapes.sqt"})

    def test_from_a_use_in_one_importer_the_others_are_found(self):
        self.write("shapes.sqt", SHAPES)
        main = 'import { area, unit } from "shapes.sqt";\nint main() { return area(unit()); }\n'
        uri = self.open("main.sqt", main)
        self.write("other.sqt", 'import { area, unit } from "shapes.sqt";\n'
                   "int f() { return area(unit()); }\n")
        found = self.references(uri, main, main.rindex("area"))
        self.assertEqual(found, [("shapes.sqt", 4), ("main.sqt", 0), ("main.sqt", 1),
                                 ("other.sqt", 0), ("other.sqt", 1)])

    def test_members_reached_without_importing_their_file(self):
        uri = self.open("shapes.sqt", SHAPES)
        self.write("made.sqt", 'import { Shape, unit } from "shapes.sqt";\n'
                   "export Shape make() { return unit(); }\n")
        self.write("user.sqt", 'import { make } from "made.sqt";\n'
                   "int f() { return make().side; }\n")
        found = self.references(uri, SHAPES, SHAPES.index("side"))
        self.assertIn(("user.sqt", 1), found)
        self.assertEqual(len(found), len(set(found)) + 1)  # `shape.side * shape.side`

    def test_the_editor_text_of_unsaved_files_counts(self):
        uri = self.open("shapes.sqt", SHAPES)
        self.write("main.sqt", "int main() { return 0; }\n")
        changed = 'import { unit } from "shapes.sqt";\n\n\nint main() { return unit().side; }\n'
        main = uri_of(self.root / "main.sqt")
        self.server.open(main, changed)
        self.open("new.sqt", 'import { unit } from "shapes.sqt";\nint g() { return unit().side; }\n',
                  saved=False)
        found = self.references(uri, SHAPES, SHAPES.index("unit"))
        self.assertEqual(found, [("shapes.sqt", 8), ("main.sqt", 0), ("main.sqt", 3),
                                 ("new.sqt", 0), ("new.sqt", 1)])
        # and the unsaved text of the declaring file is what the others are checked against
        moved = "\n\n" + SHAPES
        self.server.change(uri, 2, moved)
        found = self.references(uri, moved, moved.index("unit"))
        self.assertEqual(found[0], ("shapes.sqt", 10))
        self.assertIn(("new.sqt", 1), found)

    def test_a_local_stays_in_its_file_and_broken_importers_do_no_harm(self):
        uri = self.open("shapes.sqt", SHAPES)
        self.write("broken.sqt", 'import { unit } from "shapes.sqt";\nint f( { return unit(\n')
        self.write("gone.sqt", 'import { unit } from "nowhere.sqt";\nint f() { return 0; }\n')
        self.write("same.sqt", 'import { unit } from "shapes.sqt";\n'
                   "int g() { let one : int = unit().side; return one; }\n")
        self.assertEqual(self.references(uri, SHAPES, SHAPES.index("one")),
                         [("shapes.sqt", 9), ("shapes.sqt", 10)])
        self.assertEqual(self.references(uri, SHAPES, SHAPES.index("shape :")),
                         [("shapes.sqt", 4), ("shapes.sqt", 5), ("shapes.sqt", 5)])
        self.assertIn(("same.sqt", 1), self.references(uri, SHAPES, SHAPES.index("unit")))

    def test_class_method_across_files(self):
        uri = self.open("shapes.sqt", SHAPES)
        self.write("main.sqt", 'import { Counter } from "shapes.sqt";\nint main() {\n'
                   "    let c : Counter = new Counter();\n    c.add();\n    return c.total;\n}\n")
        self.assertEqual(self.references(uri, SHAPES, SHAPES.index("add")),
                         [("shapes.sqt", 18), ("main.sqt", 3)])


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
