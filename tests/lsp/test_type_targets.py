#!/usr/bin/env python3
"""`saqut lsp`: textDocument/typeDefinition and textDocument/implementation.
usage: python3 test_type_targets.py <path-to-saqut> [unittest args]"""
import feature_case
from feature_case import BROKEN, Case, at, slice_of

TYPE = "textDocument/typeDefinition"
IMPLEMENTATION = "textDocument/implementation"
SHAPES = """export interface Shape {
    int area();
}
export class Square implements Shape {
    public int area() { return 1; }
}
export class Big extends Square {
    public size : int;
    Big() { this.size = 2; }
}
export class Other {
    public int area() { return 3; }
}
export enum Color { Red, Green }
export struct Box { side : int; color : Color; }
export opt<Box> find() { return null; }
"""
MAIN = """import { Shape, Box, Color, find, Big } from "shapes.sqt";
class Circle implements Shape {
    public int area() { return 2; }
}
int main() {
    let g : Box[] = [];
    let found = 1;
    let c : Color = Color.Red;
    const box : opt<Box> = find();
    let big = new Big();
    print(g.length + found + big.size);
    return 0;
}
"""


class TypeTargetsTest(Case):
    def setUp(self):
        super().setUp()
        self.shapes = self.open("shapes.sqt", SHAPES)
        self.main = self.open("main.sqt", MAIN)

    def type_of(self, needle, shift=0):
        found = self.ask(TYPE, self.main, position=at(MAIN, needle, shift=shift))
        if found is None:
            return None
        self.assertEqual(found["uri"], self.shapes)
        return slice_of(SHAPES, found["range"])

    def test_type_of_variables(self):
        self.assertEqual(self.type_of("g : Box"), "Box")
        self.assertEqual(self.type_of("c : Color"), "Color")
        self.assertEqual(self.type_of("box : opt"), "Box")
        self.assertEqual(self.type_of("find();"), "Box")
        self.assertEqual(self.type_of("big.size"), "Big")
        self.assertIsNone(self.type_of("found ="))

    def implementations(self, needle, occurrence=0, shift=0):
        found = self.ask(IMPLEMENTATION, self.shapes,
                         position=at(SHAPES, needle, occurrence, shift)) or []
        texts = {self.shapes: SHAPES, self.main: MAIN}
        return sorted((f["uri"].rsplit("/", 1)[1], f["range"]["start"]["line"],
                       slice_of(texts[f["uri"]], f["range"])) for f in found)

    def test_classes_of_an_interface(self):
        self.assertEqual(self.implementations("Shape"),
                         [("main.sqt", 1, "Circle"), ("shapes.sqt", 3, "Square"),
                          ("shapes.sqt", 6, "Big")])

    def test_subclasses(self):
        self.assertEqual(self.implementations("Square"), [("shapes.sqt", 6, "Big")])

    def test_methods_of_an_interface(self):
        # Other.area() is unrelated
        self.assertEqual(self.implementations("area"),
                         [("main.sqt", 2, "area"), ("shapes.sqt", 4, "area")])

    def test_broken_files(self):
        for number, text in enumerate(BROKEN):
            uri = self.open("b%d.sqt" % number, text)
            for method in (TYPE, IMPLEMENTATION):
                self.ask(method, uri, position={"line": 0, "character": 7})
        self.server.alive()


if __name__ == "__main__":
    feature_case.main()
