#!/usr/bin/env python3
"""Completion on half written programs. usage: python3 test_typing.py <path-to-saqut>"""
import typing_case

TYPES = """import { Map } from "map";
struct Point { x : int; y : int; }
enum Color { Red, Green }
interface Shape { int area(); }
class Base { public Base() {} }
class Meter { public Meter(a : int, b : int) {} public void add(a : int, b : int) {} }
"""


class TypingTest(typing_case.TypingCase):
    def names(self, marked):
        result = self.ask("completion", marked)
        items = result["items"] if isinstance(result, dict) else result
        return [item["label"] for item in items]

    def body(self, statements):
        return self.names(TYPES + "void main() {\n    let done : int = 1;\n    " + statements
                          + "\n}\n")

    def test_locals_while_arguments_are_missing(self):
        for statements in ("let m = new Meter(1, 2);\n    m.add(d|",
                           "let s = \"abc\";\n    s.slice(d|",
                           "for (let i : int = 0; i < 3; i += 1) {\n        Color.from(1, d|",
                           "let x = 1;\n    x.toString(d|"):
            with self.subTest(statements):
                self.assertIn("done", self.body(statements))

    def test_types_in_type_arguments(self):
        for statements in ("let x : Map<|", "let x = new Map<|", "let x : channel<|",
                           "let x : Map<string, Po|>"):
            with self.subTest(statements):
                names = self.body(statements)
                self.assertIn("Point", names)
                self.assertNotIn("done", names)
                self.assertNotIn("return", names)

    def test_a_comparison_is_not_a_type(self):
        self.assertIn("done", self.body("if (done < d|"))

    def test_type_parameters(self):
        names = self.names("T first<T>(a : T[]) {\n    let best : |\n}\nvoid main() {}\n")
        self.assertIn("T", names)

    def test_class_members_begin_with_modifiers_and_types(self):
        for source in ("class A {\n    |\n}\n", "class A {\n    public |\n}\n",
                       "class A {\n    public a : int;\n    pri|\n}\n"):
            with self.subTest(source):
                names = self.names(TYPES + source)
                self.assertIn("int", names)
                self.assertIn("Point", names)
                self.assertIn("static", names)
                self.assertNotIn("return", names)
                self.assertNotIn("print", names)

    def test_a_method_body_is_not_a_member_start(self):
        names = self.names(TYPES + "class A {\n    void f() {\n        |\n    }\n}\n")
        self.assertIn("return", names)

    def test_constraints(self):
        for source in ("T first<T : |", "class Box<K : Comp|> {}\n"):
            with self.subTest(source):
                names = self.names(TYPES + source)
                self.assertEqual(sorted(names), ["Comparable", "Equatable", "Hashable",
                                                 "Serializable", "Shape"])

    def labels(self, statements):
        result = self.ask("signatureHelp", TYPES + "void main() {\n    " + statements + "\n}\n")
        return [] if result is None else [s["label"] for s in result["signatures"]]

    def test_signatures_show_the_receivers_types(self):
        for statements, expected in (
                ("let p : Point[] = [];\n    p.slice(|",
                 "Point[] slice(start : int, stop : int)"),
                ("let p : Point[] = [];\n    p.push(|", "void push(value : Point)"),
                ("let c : channel<Point> = channel<Point>(1);\n    c.send(|",
                 "bool send(value : Point)")):
            with self.subTest(statements):
                self.assertEqual(self.labels(statements), [expected])
        self.assertEqual(self.labels("let m = new Map<string, int>();\n    m.set(|"),
                         ["void set(key : string, value : int)"])

    def test_signature_of_error(self):
        self.assertEqual(self.labels("let e = Error(|"),
                         ["Error Error(message : string, type : ErrorType, code : string)",
                          "Error Error(message : string, cause : Error)"])

    def test_extends_and_implements(self):
        self.assertEqual(sorted(self.names(TYPES + "class A extends |\n")),
                         ["Base", "Map", "Meter"])  # classes only
        self.assertEqual(self.names(TYPES + "class A implements |\n"), ["Shape"])
        self.assertEqual(self.names(TYPES + "class A extends Base implements Sh| {}\n"), ["Shape"])

    def test_extern_block_lists_c_types(self):
        for source in ("extern \"libc.so.6\" as c {\n    |\n}\n",
                       "extern \"libc.so.6\" as c {\n    c_int abs(n : int);\n    int f(n : |"):
            with self.subTest(source):
                names = self.names(source)
                self.assertIn("c_ulong", names)
                self.assertNotIn("print", names)
                self.assertNotIn("while", names)

    def test_an_enum_place_offers_the_values_first(self):
        head = ("Color pick(c : Color) { return c; }\nstruct Dot { color : Color; }\n")
        for statements in ("let c : Color = |", "let c : opt<Color> = |",
                           "let c = Color.Red;\n    c = |", "let c = Color.Red;\n    if (c == |",
                           "let c = Color.Red;\n    if (c != |", "pick(|",
                           "let d : Dot = { color = |"):
            with self.subTest(statements):
                names = self.names(TYPES + head + "void main() {\n    " + statements + "\n}\n")
                self.assertEqual(names[:2], ["Color.Red", "Color.Green"])
                self.assertIn("Color", names[2:])
        names = self.names(TYPES + "Color f() {\n    return |\n}\nvoid main() {}\n")
        self.assertEqual(names[:2], ["Color.Red", "Color.Green"])
        self.assertNotIn("Color.Red", self.body("let n : int = |"))

    def test_case_offers_the_values(self):
        names = self.body("let c : Color = Color.Red;\n    switch (c) { case |")
        self.assertEqual(names[:2], ["Color.Red", "Color.Green"])
        names = self.body("let c : Color = Color.Red;\n    switch (c) {\n        "
                          "case Color.Red: break;\n        case |\n    }")
        self.assertIn("Color.Green", names)


if __name__ == "__main__":
    typing_case.run()
