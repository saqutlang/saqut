#!/usr/bin/env python3
"""Hover on a variable, field or value shows the inside of its type.
usage: python3 test_hover_body.py <path-to-saqut>"""
import re

import typing_case

TYPES = """struct Point { x : int; y : int; }
enum Color { Red, Green = 22, Blue }
interface Named { string label(); }
class Box<T> {
    public v : T;
    hidden : int;
    public Box(v : T) { this.v = v; this.hidden = 1; }
    public T get() { return this.v; }
}
class Paint { public color : Color; public at : opt<Point>; public Paint() { this.color = Color.Red; this.at = null; }
    public Color pick() { return this.color; } }
Color make() { return Color.Blue; }
"""

POINT = "struct Point {\n    x : int;\n    y : int;\n}"
COLOR = "enum Color {\n    Red,\n    Green = 22,\n    Blue,\n}"
BOX = "class Box<T> {\n    public v : T;\n    public Box(v : T);\n    public T get();\n}\n// T = int"

# (statements of a function, expected second block)
CASES = [
    ("let po|int : Point = { x = 1, y = 2 };", POINT),
    ("let p : Point = { x = 1, y = 2 };\n    print(p|.x);", POINT),
    ("let c : Co|lor[] = [];\n", None),
    ("let c|s : Color[] = [];", COLOR),
    ("let o|p : opt<Point> = null;", POINT),
    ("let c|h : channel<Point> = channel<Point>(1);", POINT),
    ("let m|x : mutex<Point[]> = new mutex<Point[]>([]);", POINT),
    ("let c = Color.Gr|een;", COLOR),
    ("const K : Color = Color.Green;\n    print(K| as int);", COLOR),
    ("let c = Color.Green;\n    switch (c) { case Color.Bl|ue: break; default: break; }", COLOR),
    ("let cs : Color[] = [];\n    for (let o|ne : Color in cs) { print(one as int); }", COLOR),
    ("let b : Box<int> = new Box<int>(3);\n    print(b|.get());", BOX),
    ("let b = new Bo|x<int>(3);", BOX.replace("\n// T = int", "")),
    ("let a = new Paint();\n    let k = a.col|or;", COLOR),
    ("let a = new Paint();\n    let k = a.a|t;", POINT),
    ("let c = ma|ke();", COLOR),
    ("let c : Color = Color.Red;\n    switch (c|) { case Color.Red: break; default: break; }", COLOR),
    ("let c = new Paint().pi|ck();", COLOR),
]


class HoverBodyTest(typing_case.TypingCase):
    def blocks(self, marked):
        value = self.ask("hover", marked)["contents"]["value"]
        return re.findall(r"```saqut\n(.*?)\n```", value, re.S)

    def check(self, source, expected):
        blocks = self.blocks(source)
        self.assertEqual(blocks[1] if len(blocks) > 1 else None, expected, source)

    def test_body_below_the_declaration(self):
        for statements, expected in CASES:
            with self.subTest(statements):
                self.check(TYPES + "void main() {\n    " + statements + "\n}\n", expected)

    def test_with_an_error_elsewhere(self):
        for statements, expected in CASES:
            with self.subTest(statements):
                self.check(TYPES + "void main() {\n    " + statements + "\n}\n"
                           "void broken() { let z : int = \"x\"; nothing(); }\n", expected)

    def test_on_a_half_written_line(self):
        self.check(TYPES + "void main() {\n    let p : Point = { x = 1, y = 2 };\n    p|.\n}\n", POINT)
        self.check(TYPES + "void main() {\n    let c = Color.Green;\n    if (c| == \n}\n", COLOR)

    def test_parameter_field_and_static_const(self):
        self.check(TYPES + "void f(p| : Point) {}\nvoid main() {}\n", POINT)
        self.check("struct P { x : int; }\nstruct Q { in|ner : opt<P>; }\nvoid main() {}\n",
                   "struct P {\n    x : int;\n}")
        self.check("enum E { A }\nclass C { public static const D : E = E.A; }\n"
                   "void main() { let _e = C.D|; }\n", "enum E {\n    A,\n}")

    def test_the_declaration_of_a_function_shows_what_it_returns(self):
        self.check(TYPES + "Color ma|ke2() { return Color.Red; }\nvoid main() {}\n", COLOR)

    def test_words_without_a_declaration(self):
        source = "void f(c : chan|nel<int>) {}\nvoid main() {}\n"
        self.assertIn("opt<T> receive();", self.blocks(source)[0])
        self.assertIn("lock (", self.blocks("void f(m : mut|ex<int>) {}\nvoid main() {}\n")[0])
        source = "void main() { let a = ato|mic<int>(0); }\n"
        self.assertIn("compareExchange", self.blocks(source)[0])
        source = "T f<T : Compa|rable>(a : T) { return a; }\nvoid main() {}\n"
        self.assertEqual(self.blocks(source), ["constraint Comparable"])

    def test_private_members_only_inside_the_class(self):
        source = ("class C { public a : int; b : int; public C() { this.a = 1; this.b = 2; }\n"
                  "    public int sum(other| : C) { return other.a; } }\nvoid main() {}\n")
        self.assertIn("private b : int;", self.blocks(source)[1])
        source = ("class C { public a : int; b : int; public C() { this.a = 1; this.b = 2; } }\n"
                  "void main() { let c| = new C(); }\n")
        self.assertNotIn(" b : int", self.blocks(source)[1])

    def test_built_in_and_standard_types(self):
        blocks = self.blocks("import { File } from \"fs\";\nvoid use(f| : File) {}\n"
                             "void main() {}\n")
        self.assertIn("path : string;", blocks[1])
        blocks = self.blocks("void main() { let e| = Error(\"a\", ErrorType.Other, \"b\"); }\n")
        self.assertIn("message : string;", blocks[1])
        blocks = self.blocks("void main() { let t = ErrorType.Oth|er; }\n")
        self.assertIn("NotFound,", blocks[1])

    def test_a_long_body_is_cut(self):
        fields = " ".join("f%d : int;" % i for i in range(40))
        blocks = self.blocks("struct Long { %s }\nvoid f(v| : Long) {}\nvoid main() {}\n" % fields)
        self.assertIn("    f23 : int;\n    // 16 more members\n}", blocks[1])
        self.assertNotIn("f24", blocks[1])

    def test_nothing_for_plain_values_and_functions(self):
        for source in ("void main() { let n| : int = 1; }\n",
                       "void f() {}\nvoid main() { f|(); }\n"):
            self.assertEqual(len(self.blocks(source)), 1, source)


if __name__ == "__main__":
    typing_case.run()
