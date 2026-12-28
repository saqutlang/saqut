#!/usr/bin/env python3
"""`saqut lsp`: prepareRename and rename across the files of the project. Every accepted rename is
applied to the files, which must still pass `saqut check` and print what they printed before.
usage: python3 test_rename.py <path-to-saqut> [unittest args]"""
import os
import pathlib
import subprocess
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
    return shape.side * shape.side; // the area of a shape: side
}

export int area(side : int) {
    return side * side;
}

export Shape unit() {
    let one : Shape = {side = 1};
    return one;
}

export enum Color {
    Red,
    Green
}

export interface Named {
    string name();
}

export class Base implements Named {
    public total : int;
    Base() {
        this.total = 2;
    }
    public virtual string name() {
        return "base";
    }
    public static int twice(value : int) {
        return value * 2;
    }
    public static const LIMIT : int = 7;
}

export T first<T>(items : T[]) {
    let head : T = items[0];
    return head;
}

export const UNIT : string = "cm area";
"""

MAIN = """import { Shape, area, unit, Color, Named, Base, first, UNIT } from "shapes.sqt";
import { area as size } from "shapes.sqt";

class Derived extends Base {
    Derived() {
        super();
    }
    public override string name() {
        return "derived";
    }
}

string describe(item : Named) {
    return item.name();
}

string color(value : Color) {
    switch (value) {
        case Color.Red: return "red";
        case Color.Green: return "green";
    }
}

int main() {
    let s : Shape = {side = 3};
    let d : Derived = new Derived();
    let b : Base = new Base();
    print(area(s) + area(unit()) + size(4));
    print(describe(d) + describe(b) + d.name());
    print(color(Color.Green) + UNIT);
    print(d.total + Base.twice(Base.LIMIT) + first([5, 6]));
    let count : int = 0;
    for (let i : int = 0; i < 3; i += 1) {
        count += i;
    }
    print(count);
    return 0;
}
"""


def position_of(text, offset):
    before = text[:offset]
    line = before[before.rfind("\n") + 1:]
    return {"line": before.count("\n"), "character": len(line.encode("utf-16-le")) // 2}


def offset_of(text, position):
    lines = text.split("\n")
    start = sum(len(line) + 1 for line in lines[:position["line"]])
    units = 0
    for index, letter in enumerate(lines[position["line"]] + "\n"):
        if units >= position["character"]:
            return start + index
        units += len(letter.encode("utf-16-le")) // 2
    return start + len(lines[position["line"]])


def apply(text, edits):
    ranges = sorted(((offset_of(text, e["range"]["start"]), offset_of(text, e["range"]["end"]),
                      e["newText"]) for e in edits), reverse=True)
    for begin, end, new in ranges:
        text = text[:begin] + new + text[end:]
    return text


class Case(unittest.TestCase):
    files = {"shapes.sqt": SHAPES, "main.sqt": MAIN}

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut ren ığ ")
        self.addCleanup(self.directory.cleanup)
        self.root = pathlib.Path(self.directory.name).resolve()
        params = {"workspaceFolders": [{"uri": uri_of(self.root), "name": "w"}]}
        self.server = Server(SAQUT, params=params)
        self.addCleanup(self.server.kill)
        self.texts = {}
        for name, text in self.files.items():
            self.write(name, text)

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode("utf-8"))
        self.texts[name] = text

    def open(self, name):
        self.server.open(uri_of(self.root / name), self.texts[name])

    def ask(self, method, name, marker, extra=None, skip=0):
        """`marker`: the text whose `skip`th character the cursor is on."""
        uri = uri_of(self.root / name)
        offset = self.texts[name].index(marker) + skip
        params = {"textDocument": {"uri": uri},
                  "position": position_of(self.texts[name], offset)}
        params.update(extra or {})
        return self.server.request("textDocument/" + method, params)

    def run_program(self, entry="main.sqt"):
        check = subprocess.run([SAQUT, "check", str(self.root / entry)], capture_output=True,
                               text=True, timeout=120)
        self.assertEqual(check.returncode, 0, check.stderr + check.stdout)
        run = subprocess.run([SAQUT, str(self.root / entry)], capture_output=True, text=True,
                             timeout=120)
        self.assertEqual(run.returncode, 0, run.stderr)
        return run.stdout

    def rename(self, name, marker, new, skip=0, entry="main.sqt"):
        """Renames, applies and checks the program; returns {file: new text}."""
        before = self.run_program(entry)
        reply = self.ask("rename", name, marker, {"newName": new}, skip)
        self.assertIn("result", reply, reply)
        changed = {}
        for uri, edits in reply["result"]["changes"].items():
            names = [n for n in self.texts if uri_of(self.root / n) == uri]
            self.assertEqual(len(names), 1, uri)
            changed[names[0]] = apply(self.texts[names[0]], edits)
        for changed_name, text in changed.items():
            self.write(changed_name, text)
        self.assertEqual(self.run_program(entry), before)
        return changed

    def refuses(self, name, marker, new, because, skip=0):
        reply = self.ask("rename", name, marker, {"newName": new}, skip)
        self.assertIn("error", reply, reply)
        self.assertIn(because, reply["error"]["message"])


class RenameTest(Case):
    def test_capability(self):
        self.assertEqual(self.server.capabilities["renameProvider"], {"prepareProvider": True})

    def test_prepare_answers_the_name_under_the_cursor(self):
        self.open("main.sqt")
        result = self.ask("prepareRename", "main.sqt", "count : int", skip=2)["result"]
        self.assertEqual(result["placeholder"], "count")
        self.assertEqual(result["range"]["end"]["character"]
                         - result["range"]["start"]["character"], 5)

    def test_prepare_refuses_what_is_no_name(self):
        self.open("main.sqt")
        for marker in ["print(area", "int main", "return 0", "super()", '"red"']:
            reply = self.ask("prepareRename", "main.sqt", marker, skip=1)
            self.assertIn("error", reply, marker)

    def test_local(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "count : int", "sum")
        self.assertEqual(sorted(changed), ["main.sqt"])
        self.assertIn("sum += i;", changed["main.sqt"])
        self.assertNotIn("count", changed["main.sqt"])

    def test_parameter_leaves_comments(self):
        self.open("shapes.sqt")
        changed = self.rename("shapes.sqt", "shape : Shape", "form")
        self.assertIn("return form.side * form.side; // the area of a shape: side",
                      changed["shapes.sqt"])

    def test_function_with_overloads_and_alias(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "area(s)", "surface")
        self.assertIn("int surface(shape : Shape)", changed["shapes.sqt"])
        self.assertIn("int surface(side : int)", changed["shapes.sqt"])
        self.assertIn("surface as size", changed["main.sqt"])
        self.assertIn("size(4)", changed["main.sqt"])
        self.assertIn('"cm area"', changed["shapes.sqt"])

    def test_alias_is_local_to_its_file(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "size(4)", "measure")
        self.assertEqual(sorted(changed), ["main.sqt"])
        self.assertIn("area as measure", changed["main.sqt"])
        self.assertIn("measure(4)", changed["main.sqt"])

    def test_from_the_declaring_file_without_the_importer_open(self):
        self.open("shapes.sqt")
        changed = self.rename("shapes.sqt", "unit()", "one")
        self.assertIn("area(one())", changed["main.sqt"])

    def test_struct_and_its_field_in_literals(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "Shape = {", "Square")
        self.assertIn("struct Square", changed["shapes.sqt"])
        changed = self.rename_again("main.sqt", "side = 3", "edge")
        self.assertIn("{edge = 3}", changed["main.sqt"])
        self.assertIn("{edge = 1}", changed["shapes.sqt"])
        self.assertIn("int area(side : int)", changed["shapes.sqt"])

    def rename_again(self, name, marker, new, skip=0):
        for changed_name, text in self.texts.items():
            uri = uri_of(self.root / changed_name)
            self.server.open(uri, text)
        return self.rename(name, marker, new, skip)

    def test_class_with_constructor_and_static_uses(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "Base = new", "Root")
        self.assertIn("class Root implements Named", changed["shapes.sqt"])
        self.assertIn("    Root() {", changed["shapes.sqt"])
        self.assertIn("extends Root", changed["main.sqt"])
        self.assertIn("Root.twice(Root.LIMIT)", changed["main.sqt"])

    def test_class_from_its_constructor(self):
        self.open("shapes.sqt")
        changed = self.rename("shapes.sqt", "Base() {", "Root")
        self.assertIn("new Root()", changed["main.sqt"])

    def test_interface_method_with_implementations_and_overrides(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "name();", "title", skip=1)
        self.assertIn("string title();", changed["shapes.sqt"])
        self.assertIn("virtual string title()", changed["shapes.sqt"])
        self.assertIn("override string title()", changed["main.sqt"])
        self.assertIn("item.title()", changed["main.sqt"])
        self.assertIn("d.title()", changed["main.sqt"])

    def test_override_renames_the_interface_too(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", 'name() {\n        return "derived"', "title")
        self.assertIn("string title();", changed["shapes.sqt"])

    def test_interface_enum_and_member(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "Named) {", "Titled")
        self.assertIn("implements Titled", changed["shapes.sqt"])
        changed = self.rename_again("main.sqt", "Color.Green)", "Lime", skip=6)
        self.assertIn("case Color.Lime:", changed["main.sqt"])
        changed = self.rename_again("main.sqt", "Color.Lime)", "Paint")
        self.assertIn("enum Paint", changed["shapes.sqt"])
        self.assertIn("value : Paint", changed["main.sqt"])

    def test_field_static_members_and_constant(self):
        self.open("main.sqt")
        changed = self.rename("main.sqt", "total + Base", "amount")
        self.assertIn("this.amount = 2", changed["shapes.sqt"])
        changed = self.rename_again("main.sqt", "twice(", "double_")
        self.assertIn("static int double_(value : int)", changed["shapes.sqt"])
        changed = self.rename_again("main.sqt", "LIMIT)", "MOST")
        self.assertIn("const MOST : int = 7", changed["shapes.sqt"])
        changed = self.rename_again("main.sqt", "UNIT)", "METRE")
        self.assertIn("const METRE : string", changed["shapes.sqt"])

    def test_generic_parameter(self):
        self.open("shapes.sqt")
        changed = self.rename("shapes.sqt", "T first<T>", "Item")
        self.assertIn("Item first<Item>(items : Item[])", changed["shapes.sqt"])
        self.assertIn("let head : Item", changed["shapes.sqt"])

    def test_refuses_built_in_and_standard_names(self):
        self.open("main.sqt")
        self.refuses("main.sqt", "print(count)", "show", "built in")
        self.refuses("main.sqt", "main()", "start", "program starts")

    def test_refuses_reserved_and_invalid_names(self):
        self.open("main.sqt")
        for new, because in [("int", "reserved"), ("match", "reserved"), ("2x", "not a name"),
                             ("a b", "not a name"), ("", "not a name"), ("__x", "reserved"),
                             ("print", "built-in")]:
            self.refuses("main.sqt", "count : int", new, because)

    def test_refuses_conflicts(self):
        self.open("main.sqt")
        self.refuses("main.sqt", "area(s)", "unit", "already declared")
        self.refuses("main.sqt", "area(s)", "describe", "already declared")
        self.refuses("main.sqt", "total + Base", "name", "already declared")
        self.refuses("main.sqt", "Color.Green)", "Red", "already declared", skip=6)
        self.refuses("main.sqt", "count : int", "d", "")

    def test_refuses_a_change_of_meaning(self):
        text = "int limit = 3;\n\nint main() {\n    let other : int = 1;\n" \
               "    print(limit + other);\n    return 0;\n}\n"
        text = "let limit : int = 3;\n\nint main() {\n    let other : int = 1;\n" \
               "    if (other > 0) {\n        print(limit + other);\n    }\n    return 0;\n}\n"
        self.write("shadow.sqt", text)
        self.open("shadow.sqt")
        self.refuses("shadow.sqt", "other : int", "limit", "")
        self.refuses("shadow.sqt", "limit : int", "other", "")

    def test_refuses_a_file_with_errors(self):
        self.write("main.sqt", MAIN.replace("int main() {", "int main() {\n    let x : int = y;"))
        self.open("main.sqt")
        self.refuses("main.sqt", "count : int", "sum", "fix the errors first")

    def test_refuses_when_an_importer_has_errors(self):
        self.write("other.sqt", 'import { unit } from "shapes.sqt";\nvoid f() { unit() + ; }\n')
        self.open("shapes.sqt")
        self.refuses("shapes.sqt", "unit()", "one", "fix the errors first")

    def test_unsaved_text_and_utf16(self):
        self.open("main.sqt")
        uri = uri_of(self.root / "main.sqt")
        text = MAIN.replace("    print(count);", '    print("ışık 😀" + count.toString());')
        self.server.change(uri, 2, text)
        self.texts["main.sqt"] = text
        reply = self.ask("rename", "main.sqt", "count.to", {"newName": "toplam"})
        edited = apply(text, reply["result"]["changes"][uri])
        self.assertIn('print("ışık 😀" + toplam.toString());', edited)

    def test_crlf(self):
        text = MAIN.replace("\n", "\r\n")
        self.write("main.sqt", text)
        self.open("main.sqt")
        changed = self.rename("main.sqt", "count : int", "sum")
        self.assertEqual(changed["main.sqt"], text.replace("count", "sum"))


EDGES = """class Box<T> {
    public value : T;
    public Box(value : T) {
        this.value = value;
    }
    public T get() {
        return this.value;
    }
    public static int zero() {
        return 0;
    }
}

let total : int = 0;

int apply(change : int(int), start : int) {
    return change(start);
}

int triple(n : int) {
    return n * 3;
}

void work(jobs : channel<int>, done : channel<int>) {
    for (const job : int in jobs) {
        done.send(job);
    }
}

Result<int> parse(text : string) {
    return int.parse(text);
}

int main() {
    let box : Box<int> = new Box(5);
    let step : int = 2;
    print(apply(int(n : int) { return n + step + total; }, box.get()));
    print(triple(box.value) + Box<int>.zero());
    let parsed : int = parse("x") catch problem {
        print(problem.message);
        yield 4;
    };
    let jobs : channel<int> = channel<int>(4);
    let done : channel<int> = channel<int>(4);
    spawn work(jobs, done);
    jobs.send(parsed);
    jobs.close();
    total += 1;
    print(done.receive() ?? 0);
    return 0;
}
"""


class EdgeTest(Case):
    files = {"main.sqt": EDGES}

    def test_every_kind_of_local_and_global(self):
        for marker, new, skip in [("step : int", "stride", 0), ("n : int) { return", "m", 0),
                                  ("job : int", "item", 0), ("problem {", "failure", 0),
                                  ("total : int", "sum", 0), ("jobs : channel<int> = ", "queue", 0),
                                  ("triple(box", "thrice", 0), ("work(jobs, done)", "drain", 0),
                                  ("Box(5)", "Holder", 0), ("T get", "Item", 0),
                                  ("value;\n    }\n    public static", "content", 0),
                                  ("zero());", "none", 0), ("change(start)", "operation", 0)]:
            with self.subTest(marker):
                self.write("main.sqt", EDGES)
                self.server.open(uri_of(self.root / "main.sqt"), EDGES)
                changed = self.rename("main.sqt", marker, new, skip)
                self.assertIn(new, changed["main.sqt"])
                self.server.notify("textDocument/didClose",
                                   {"textDocument": {"uri": uri_of(self.root / "main.sqt")}})

    def test_unsaved_buffer_without_a_file(self):
        uri = "untitled:Untitled-1"
        text = "int main() {\n    let a : int = 1;\n    return a;\n}\n"
        self.server.open(uri, text)
        reply = self.server.request("textDocument/rename", {
            "textDocument": {"uri": uri}, "position": {"line": 2, "character": 11},
            "newName": "b"})
        self.assertEqual(apply(text, reply["result"]["changes"][uri]),
                         text.replace(" a", " b"))


class FamilyTest(Case):
    """A class links two members without writing their name: it inherits one and implements the
    other."""
    files = {
        "a.sqt": "export interface Shown {\n    string show();\n}\n",
        "b.sqt": 'export class Base {\n    public string show() {\n        return "b";\n'
                 "    }\n}\n",
        "c.sqt": 'import { Shown } from "a.sqt";\nimport { Base } from "b.sqt";\n'
                 "export class Both extends Base implements Shown {}\n",
        "main.sqt": 'import { Shown } from "a.sqt";\nimport { Both } from "c.sqt";\n'
                    "int main() {\n    let item : Shown = new Both();\n"
                    "    print(item.show());\n    return 0;\n}\n",
        "unrelated.sqt": "class Other {\n    public string show() {\n"
                         '        return "o";\n    }\n}\n',
        "broken.sqt": "int oops( {\n",
    }

    def test_the_whole_family_is_renamed_and_nothing_else(self):
        self.open("a.sqt")
        changed = self.rename("a.sqt", "show()", "render")
        self.assertEqual(sorted(changed), ["a.sqt", "b.sqt", "main.sqt"])


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: python3 test_rename.py <path-to-saqut> [unittest args]")
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main()
