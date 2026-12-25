#!/usr/bin/env python3
"""Signature help of `saqut lsp`. `|` in a program is the cursor.
usage: python3 test_signature_help.py <path-to-saqut> [unittest args]"""
import os
import pathlib
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from client import Server, uri_of  # noqa: E402

SAQUT = None

HEAD = '''import { sqrt } from "math";
import { readFile } from "fs";

struct Point { x : int; y : int; }
// Adds two numbers.
int add(a : int, b : int) { return a + b; }
int area(width : int) { return width; }
int area(width : int, height : int) { return width * height; }
int sum(...values : int[]) { return 0; }
void apply(f : bool(int, string), n : int) { }
class Animal {
    public name : string;
    Animal(name : string, legs : int) { this.name = name; }
    public void walk(steps : int, fast : bool) { }
}
class Empty { }
enum Color { Red, Green }
'''


class SignatureHelpTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="saqut sig ığ ")
        self.addCleanup(self.directory.cleanup)
        self.server = Server(SAQUT)
        self.addCleanup(self.server.kill)
        self.count = 0

    def ask(self, marked):
        self.count += 1
        offset = marked.index("|")
        text = marked[:offset] + marked[offset + 1:]
        path = pathlib.Path(self.directory.name, "s%d.sqt" % self.count)
        path.write_text(text, encoding="utf-8")
        uri = uri_of(path)
        self.server.open(uri, text)
        before = text[:offset]
        line = before[before.rfind("\n") + 1:]
        return self.server.request("textDocument/signatureHelp", {
            "textDocument": {"uri": uri}, "position": {
                "line": before.count("\n"),
                "character": len(line.encode("utf-16-le")) // 2}})["result"]

    def body(self, line):
        return self.ask(HEAD + "int main() {\n    " + line + "\n    return 0;\n}\n")

    def assertHelp(self, result, labels, active, parameter):
        self.assertIsNotNone(result)
        signatures = result["signatures"]
        self.assertEqual([s["label"] for s in signatures], labels)
        self.assertEqual(result["activeSignature"], active)
        self.assertEqual(result["activeParameter"], parameter)

    def marked(self, result):
        """The text of the highlighted parameter."""
        signature = result["signatures"][result["activeSignature"]]
        begin, end = signature["parameters"][result["activeParameter"]]["label"]
        return signature["label"][begin:end]

    def test_capability(self):
        self.assertEqual(self.server.capabilities["signatureHelpProvider"]["triggerCharacters"],
                         ["(", ","])

    def test_function(self):
        result = self.body("add(|")
        self.assertHelp(result, ["int add(a : int, b : int)"], 0, 0)
        self.assertEqual(self.marked(result), "a : int")
        self.assertEqual(result["signatures"][0]["documentation"], "Adds two numbers.")
        result = self.body("add(1, |);")
        self.assertEqual(self.marked(result), "b : int")

    def test_overloads(self):
        labels = ["int area(width : int)", "int area(width : int, height : int)"]
        self.assertHelp(self.body("area(|"), labels, 0, 0)
        self.assertHelp(self.body("area(1, |"), labels, 1, 1)

    def test_variadic(self):
        result = self.body("sum(1, 2, 3, |")
        self.assertEqual(self.marked(result), "...values : int[]")

    def test_innermost_and_after_it(self):
        result = self.body("add(area(|), 2);")
        self.assertEqual(result["signatures"][0]["label"], "int area(width : int)")
        result = self.body("add(area(1), |);")
        self.assertEqual(self.marked(result), "b : int")
        result = self.body("add((1 + |), 2);")
        self.assertEqual(self.marked(result), "a : int")

    def test_commas_that_do_not_count(self):
        for line in ('add("a, b(, c", |', "add([1, 2, 3][0], |", "add(area(1, 2), |",
                     "add(new Pair<int, int>(1, 2), |", "add(a[1, |"):
            expected = "b : int" if line != "add(a[1, |" else "a : int"
            self.assertEqual(self.marked(self.body(line)), expected, line)

    def test_lambda_argument(self):
        result = self.body("apply(bool(a : int, b : string) { return a > 0; }, |")
        self.assertEqual(self.marked(result), "n : int")
        result = self.body("apply(bool(a : int, |")
        self.assertEqual(self.marked(result), "f : bool(int, string)")
        result = self.body("apply(bool(a : int, b : string) { return add(1, |")
        self.assertEqual(self.marked(result), "b : int")

    def test_function_parameter(self):
        result = self.ask(HEAD + "void run(pick : bool(int, string)) {\n    pick(1, |\n}\n")
        self.assertHelp(result, ["bool pick(int, string)"], 0, 1)

    def test_methods_and_constructors(self):
        result = self.body('let a : Animal = new Animal("x", |')
        self.assertHelp(result, ["Animal(name : string, legs : int)"], 0, 1)
        result = self.body('let a : Animal = new Animal("x", 4);\n    a.walk(2, |')
        self.assertHelp(result, ["void walk(steps : int, fast : bool)"], 0, 1)
        self.assertHelp(self.body("let e : Empty = new Empty(|"), ["Empty()"], 0, 0)

    def test_super(self):
        result = self.ask(HEAD + "class Dog extends Animal {\n    Dog() {\n        super(|\n"
                          "    }\n}\n")
        self.assertHelp(result, ["Animal(name : string, legs : int)"], 0, 0)

    def test_standard_and_built_in_members(self):
        result = self.body("let d : double = sqrt(|")
        self.assertHelp(result, ["double sqrt(n : double)"], 0, 0)
        result = self.body('readFile("a", 0, |')
        self.assertEqual(len(result["signatures"]), 2)
        self.assertEqual(result["activeSignature"], 1)
        self.assertEqual(self.marked(result), "size : int")
        result = self.body('let s : string = "abc";\n    s.startsWith(|')
        self.assertHelp(result, ["bool startsWith(prefix : string)"], 0, 0)
        result = self.body("let l : int[] = [1];\n    l.push(|")
        self.assertHelp(result, ["void push(int)"], 0, 0)
        result = self.body("let l : int[] = int.create(3, |")
        self.assertHelp(result, ["int[] create(int)", "int[] create(int, int)"], 1, 1)
        result = self.body('let r : Result<int> = int.parse(|')
        self.assertEqual(result["signatures"][0]["parameters"].__len__(), 1)
        result = self.body("let c : Result<Color> = Color.from(|")
        self.assertHelp(result, ["Result<Color> from(int)"], 0, 0)
        result = self.body("print(|")
        self.assertHelp(result, ["void print(any value)"], 0, 0)
        result = self.body("let c : channel<int> = channel<int>(|")
        self.assertHelp(result, ["channel<T>(capacity : int)"], 0, 0)

    def test_a_mutex_has_no_members(self):
        for name in ("get", "lock", "unlock"):
            self.assertIsNone(self.body("let m : mutex<int> = mutex<int>(1);\n    m.%s(|" % name), name)

    def test_nothing_to_show(self):
        for line in ("if (|", "while (a, |", "let x : int = (1 + |", "nope(|", "add(nope(|",
                     "add(1, 2)|;", "// add(|", "let v : int = x > (|"):
            self.assertIsNone(self.body(line), line)
        self.assertIsNone(self.ask("int f(a : int, |"))
        self.assertIsNone(self.ask("opt<int> f(a : int, |"))

    def test_after_a_comparison(self):
        result = self.body("let b : bool = 1 > add(|")
        self.assertEqual(self.marked(result), "a : int")

    def test_earlier_unclosed_call(self):
        result = self.body("area(1;\n    add(|")
        self.assertEqual(result["signatures"][0]["label"], "int add(a : int, b : int)")
        self.assertIsNone(self.body("area(1;\n    let z : int = |"))

    def test_half_written_file_and_utf16(self):
        result = self.ask('int add(a : int, b : int) { return a; }\nint main() {\n'
                          '    let s : string = "ığ😀"; add(s.length, |\n')
        self.assertEqual(self.marked(result), "b : int")
        result = self.ask('int main() {\r\n    late(1, |\r\n}\r\nint late(a : int, b : int) '
                          '{ return a; }\r\n')
        self.assertEqual(self.marked(result), "b : int")
        self.server.alive()


if __name__ == "__main__":
    SAQUT = os.path.abspath(sys.argv.pop(1))
    unittest.main()
