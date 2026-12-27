// hoverAt and referencesAt.
#include "Cases.h"

#include <cstdio>

namespace saqut::language::testing {

namespace {

std::string hover(const Case &c, int mark, const std::string &file = "main.sqt") {
    auto found = c.analysis->hoverAt(c.file(file), c.at(mark, file));
    return found ? found->signature : std::string("<none>");
}

size_t uses(const Case &c, int mark, const std::string &file = "main.sqt") {
    return c.analysis->referencesAt(c.file(file), c.at(mark, file)).size();
}

void signatures() {
    Case c = load({{"main.sqt", "// The area.\n"
                                "// Never negative.\n"
                                "int $1area(side : int) { return $2side * side; }\n"
                                "struct Point { x : int; }\n"
                                "enum Color { Red, Green = 4, Blue }\n"
                                "const $3limit : int = 3;\n"
                                "int main() {\n"
                                "  let p : Point = {x = 1};\n"
                                "  let c : Color = Color.$4Blue;\n"
                                "  let a : int[] = [1];\n"
                                "  a.$5push(p.$6x);\n"
                                "  $7print(a.$8length);\n"
                                "  return $9area(limit);\n}\n"}});
    CHECK_EQ(hover(c, 1), "int area(side : int)");
    CHECK_EQ(hover(c, 2), "side : int");
    CHECK_EQ(hover(c, 3), "const limit : int");
    CHECK_EQ(hover(c, 4), "Color.Blue = 5");
    CHECK_EQ(hover(c, 5), "int[]: void push(value : int)");
    CHECK_EQ(hover(c, 6), "Point.x : int");
    CHECK_EQ(hover(c, 7), "void print(value : any)");
    CHECK_EQ(hover(c, 8), "int[]: length : int");
    auto call = c.analysis->hoverAt(c.file(), c.at(9));
    CHECK(call && call->documentation == "The area.\nNever negative.");
    CHECK_EQ(uses(c, 1), 2u);
    CHECK_EQ(uses(c, 2), 3u);
    CHECK_EQ(uses(c, 5), 0u); // a built-in has no places
    auto references = c.analysis->referencesAt(c.file(), c.at(9));
    CHECK(!references.empty() && references[0].span.begin == c.at(1));
}

std::string documentation(const std::string &above, const std::string &declaration) {
    Case c = load({{"main.sqt", above + declaration + "\nint main() { return 0; }\n"}});
    auto found = c.analysis->hoverAt(c.file("main.sqt"), c.at(1));
    return found ? found->documentation : "<none>";
}

// Everything between `/*` and `*/` above a declaration is shown.
void blockComments() {
    const std::string f = "int $1f() { return 1; }";
    CHECK_EQ(documentation("/** One line. */\n", f), "One line.");
    CHECK_EQ(documentation("/* Plain. */\n", f), "Plain.");
    CHECK_EQ(documentation("/** Same line. */ ", f), "Same line.");
    CHECK_EQ(documentation("/**\n * Adds.\n *\n * @param a the first\n *   - indented\n */\n", f),
             "Adds.\n\n@param a the first\n  - indented");
    CHECK_EQ(documentation("/*\n    Free text:\n      * a star\n    ğüş 🎉\n*/\n", f),
             "Free text:\n  * a star\nğüş 🎉");
    CHECK_EQ(documentation("/**\r\n * Windows.\r\n * Lines.\r\n */\r\n", f), "Windows.\nLines.");
    CHECK_EQ(documentation("/* outer /* inner */ rest */\n", f), "outer /* inner */ rest");
    CHECK_EQ(documentation("/** exported */\n", "export " + f), "exported");
    CHECK_EQ(documentation("/**/\n", f), "");
    CHECK_EQ(documentation("/***/\n", f), "");
    CHECK_EQ(documentation("/** far */\n\n", f), "");
    CHECK_EQ(documentation("const n : int = 1; /* about n */\n", f), "");
    CHECK_EQ(documentation("/* block */\n// line\n", f), "line");
    CHECK_EQ(documentation("// line\n/* block */\n", f), "block");
    CHECK_EQ(documentation("/** A type.\n    Two lines. */\n", "struct $1P { x : int; }"),
             "A type.\nTwo lines.");
}

// The built-in Error and ErrorType (DECISIONS.md K-169).
void errorHovers() {
    Case c = load({{"main.sqt", "int main() {\n"
                                "  let e : Error = Error(\"m\", $1ErrorType.$2NotFound);\n"
                                "  print(e.$3stack + e.$4code + e.$5message);\n"
                                "  let k : ErrorType = e.$6type;\n"
                                "  return 0;\n}\n"}});
    CHECK(hover(c, 1).rfind("enum ErrorType {\n    Other,\n    NotFound,\n", 0) == 0);
    CHECK_EQ(hover(c, 2), "ErrorType.NotFound = 1");
    CHECK_EQ(hover(c, 3), "stack : string");
    CHECK_EQ(hover(c, 4), "code : string");
    CHECK_EQ(hover(c, 5), "message : string");
    CHECK_EQ(hover(c, 6), "type : ErrorType");
}

void declarationFirst() {
    Case c =
        load({{"main.sqt", "int main() { return $1later(); }\nint $2later() { return 1; }\n"}});
    auto references = c.analysis->referencesAt(c.file(), c.at(1));
    CHECK(references.size() == 2 && references[0].span.begin == c.at(2));
}

void generics() {
    Case c = load({{"main.sqt", "T first<T>(items : T[]) { return items[0]; }\n"
                                "struct Box<T> { value : T; }\n"
                                "int main() {\n"
                                "  let a : int[] = [1];\n"
                                "  let b : $1Box<int> = {value = $2first(a)};\n"
                                "  return b.$3value;\n}\n"}});
    CHECK_EQ(hover(c, 1), "struct Box<T> {\n    value : T;\n}\n// here: Box<int>");
    CHECK_EQ(hover(c, 2), "T first<T>(items : T[])\n// T = int");
    CHECK_EQ(hover(c, 3), "Box.value : T\n// T = int");
}

void sameNames() {
    Case c = load({{"main.sqt", "import { run } from \"lib.sqt\";\n"
                                "int $1value() { return 1; }\n"
                                "struct S { $2value : int; }\n"
                                "int main() {\n"
                                "  let s : S = {value = 2};\n"
                                "  let $3value : int = s.value;\n"
                                "  return value + run();\n}\n"},
                   {"lib.sqt", "int $1value() { return 2; }\n"
                               "export int run() { return value() + value(); }\n"}});
    CHECK_EQ(uses(c, 1), 1u); // shadowed by the local in main, another file has its own
    CHECK_EQ(uses(c, 2), 3u);
    CHECK_EQ(uses(c, 3), 2u);
    CHECK_EQ(uses(c, 1, "lib.sqt"), 3u);
}

void recursionCyclesAndCaptures() {
    Case c = load({{"main.sqt", "import { even } from \"b.sqt\";\n"
                                "export bool $1odd(n : int) { if (n == 0) { return false; }\n"
                                "  return even(n - 1); }\n"
                                "int run(f : int()) { return f(); }\n"
                                "int main() {\n"
                                "  let $2seen : int = 1;\n"
                                "  return run(int() { return $3seen; });\n}\n"},
                   {"b.sqt", "import { odd } from \"main.sqt\";\n"
                             "export bool even(n : int) { if (n == 0) { return true; }\n"
                             "  return $1odd(n - 1); }\n"}});
    CHECK(c.analysis->problems().empty());
    CHECK_EQ(uses(c, 1), 3u); // declaration, import, call
    CHECK_EQ(uses(c, 2), 2u);
    CHECK_EQ(hover(c, 3), "let seen : int");
    CHECK_EQ(hover(c, 1, "b.sqt"), "bool odd(n : int)");
}

void constructors() {
    Case c = load({{"main.sqt", "class $1C {\n"
                                "  public $2C(n : int) { }\n"
                                "  public int get() { return $3this.get(); } }\n"
                                "int main() { let c : C = new $4C(1); return c.get(); }\n"}});
    for (const auto &problem : c.analysis->problems())
        fprintf(stderr, "%s\n", problem.message.c_str());
    CHECK(c.analysis->problems().empty());
    auto jump = c.analysis->definitionAt(c.file(), c.at(4));
    CHECK(jump && jump->name.span.begin == c.at(2));
    CHECK_EQ(hover(c, 3), "class C {\n    public C(n : int);\n    public int get();\n}");
}

} // namespace

// DECISIONS.md L-1.1: a variable without a written type shows the type its value gave it.
void inferredTypes() {
    Case c = load(
        {{"main.sqt", "import { $1size, $2made } from \"lib.sqt\";\n"
                      "class Box<T> { public value : T; Box(value : T) { this.value = value; } }\n"
                      "const $3limit = 3;\n"
                      "let $4global = new Box(limit);\n"
                      "int main() {\n"
                      "  let $5flag = true, $6half = -0.5, $7word = \"w\";\n"
                      "  let $8box = new Box<string>(word);\n"
                      "  for (let $9i = 0; i < size; i += 1) {}\n"
                      "  return made.value;\n}\n"},
         {"lib.sqt", "export class Cell { public value : int = 0; Cell() {} }\n"
                     "export const size = 2;\n"
                     "export const made = new Cell();\n"}});
    CHECK_EQ(hover(c, 1), "const size : int");
    CHECK_EQ(hover(c, 2), "const made : Cell");
    CHECK_EQ(hover(c, 3), "const limit : int");
    CHECK_EQ(hover(c, 4), "let global : Box<int>");
    CHECK_EQ(hover(c, 5), "let flag : bool");
    CHECK_EQ(hover(c, 6), "let half : double");
    CHECK_EQ(hover(c, 7), "let word : string");
    CHECK_EQ(hover(c, 8), "let box : Box<string>");
    CHECK_EQ(hover(c, 9), "let i : int");
    CHECK_EQ(uses(c, 3), 2u);
}

void testHover() {
    inferredTypes();
    signatures();
    blockComments();
    errorHovers();
    declarationFirst();
    generics();
    sameNames();
    recursionCyclesAndCaptures();
    constructors();
}

} // namespace saqut::language::testing
