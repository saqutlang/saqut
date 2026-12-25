// completionsAt: the text is broken while it is typed.
#include "Cases.h"

#include <cstdio>

namespace saqut::language::testing {

namespace {

bool has(const std::vector<Completion> &list, const std::string &name) {
    for (const Completion &item : list)
        if (item.name == name)
            return true;
    return false;
}

std::vector<Completion> complete(const std::string &text,
                                 const std::map<std::string, std::string> &others = {}) {
    std::map<std::string, std::string> files = others;
    files["main.sqt"] = text;
    Case c = load(files);
    return c.analysis->completionsAt(c.file(), c.at(1));
}

const std::string kShapes = "struct Point { x : int; y : int; }\n"
                            "class Box { private secret : int; public size : int;\n"
                            "  public int area() { return this.size; } }\n"
                            "enum Color { Red, Green }\n";

void members() {
    const char *broken[] = {
        "int main() { let p : Point = {x=1,y=2};\n p.$1\n return 0; }",
        "int main() { let p : Point = {x=1,y=2};\n p.$1",
        "int id(a : int) { return a; }\nint main() { let p : Point = {x=1,y=2}; id(p.$1",
        "int main() { let p : Point = {x=1,y=2}; if (p.$1",
        "int main() { let p : Point = {x=1,y=2}; let z : int = p.$1\n}",
        "int main() { let p : Point = {x=1,y=2}; p.x$1 = 3; return 0; }",
    };
    for (const char *text : broken) {
        auto list = complete(kShapes + text);
        bool ok = has(list, "x") && has(list, "y") && !has(list, "main");
        if (!ok)
            fprintf(stderr, "no fields for: %s\n", text);
        CHECK(ok);
    }
    auto box = complete(kShapes + "int main() { let b : Box = new Box();\n b.$1\n}");
    CHECK(has(box, "size") && has(box, "area") && !has(box, "secret"));
    auto inside = complete("class A { private hidden : int;\n public void f() { this.$1 } }\n");
    CHECK(has(inside, "hidden") && has(inside, "f"));
    auto color = complete(kShapes + "int main() { let c : Color = Color.$1");
    CHECK(has(color, "Red") && has(color, "from"));
}

void builtinMembers() {
    auto text = complete("int main() { let s : string = \"a\";\n s.$1\n}");
    CHECK(has(text, "length") && has(text, "byteLength") && has(text, "split"));
    CHECK(!has(text, "__string_slice"));
    auto array = complete("int main() { let a : int[] = [1]; a.$1");
    CHECK(has(array, "push") && has(array, "length"));
    auto channel = complete("int main() { let c : channel<int> = new channel<int>(1); c.$1");
    CHECK(has(channel, "send") && has(channel, "receive") && has(channel, "capacity"));
    auto number = complete("int main() { let n : int = int.$1");
    CHECK(has(number, "max") && has(number, "create"));
    // the members std writes for its own structs
    auto connection = complete("import { Connection } from \"net\";\n"
                               "void serve(c : Connection) { c.$1\n}");
    CHECK(has(connection, "read") && has(connection, "write") && has(connection, "setTimeout"));
    CHECK(has(connection, "remoteAddress") && !has(connection, "netRead"));
}

// The built-in Error and ErrorType have no declaration in any file (DECISIONS.md K-169).
void errorMembers() {
    auto members = complete("int main() { let e : Error = Error(\"m\"); e.$1\n}");
    CHECK(has(members, "message") && has(members, "type") && has(members, "code"));
    CHECK(has(members, "cause") && has(members, "stack"));
    for (const Completion &item : members)
        CHECK(item.name != "stack" || item.detail == "string");
    auto kinds = complete("int main() { let t : ErrorType = ErrorType.$1");
    CHECK(has(kinds, "Other") && has(kinds, "NotFound") && has(kinds, "LimitReached"));
    auto names = complete("int main() { let t : $1");
    CHECK(has(names, "Error") && has(names, "ErrorType"));
    auto literal = complete("int main() { let e : Error = {$1");
    CHECK(has(literal, "message") && has(literal, "code") && !has(literal, "stack"));
}

void scopes() {
    auto list = complete("const top : int = 1;\n"
                         "int helper(param : int) {\n"
                         "  let before : int = 1;\n"
                         "  { let inner : int = 2; }\n"
                         "  $1\n"
                         "  let after : int = 3;\n"
                         "  return before; }\n");
    CHECK(has(list, "before") && has(list, "param") && has(list, "top") && has(list, "helper"));
    CHECK(has(list, "while") && !has(list, "after") && !has(list, "inner"));
    auto shadow = complete("int main() { let v : int = 1; { let v : string = \"\"; print($1");
    CHECK(has(shadow, "v"));
    for (const Completion &item : shadow)
        if (item.name == "v")
            CHECK_EQ(item.detail, "let v : string");
    auto types = complete("struct P { x : int; }\nint main() { let v : $1");
    CHECK(has(types, "P") && has(types, "int") && !has(types, "main"));
    CHECK(complete("int main() { // co$1\n return 0; }").empty());
    CHECK(complete("int main() { print(\"a.$1\"); return 0; }").empty());
    CHECK(has(complete("$1"), "int"));
}

void importNames() {
    std::map<std::string, std::string> library = {
        {"lib.sqt", "export int shown() { return 1; }\nint hidden() { return 2; }\n"
                    "export struct S { x : int; }\n"}};
    for (const char *text :
         {"import { $1 } from \"lib.sqt\";\n", "import { sho$1 } from \"lib.sqt\";"}) {
        auto list = complete(text, library);
        CHECK(has(list, "shown") && has(list, "S") && !has(list, "hidden"));
    }
    // a name that is imported already is not offered again
    auto next = complete("import { shown, $1 } from \"lib.sqt\";", library);
    CHECK(has(next, "S") && !has(next, "shown") && !has(next, "hidden"));
}

} // namespace

// DECISIONS.md L-1.1: members come from the type the value gave; half written `let`s are harmless.
void inferredMembers() {
    const std::string classes = "class Box<T> { public value : T; private secret : int = 0;\n"
                                "  Box(value : T) { this.value = value; } }\n";
    auto object = complete(classes + "int main() { let b = new Box(1);\n b.$1\n}");
    CHECK(has(object, "value") && !has(object, "secret"));
    auto global = complete(classes + "let b = new Box<int>(1);\nint main() { b.$1");
    CHECK(has(global, "value"));
    auto text = complete("int main() { let s = \"a\";\n s.$1\n}");
    CHECK(has(text, "length") && has(text, "split"));
    auto nested = complete(classes + "int main() { let b = new Box(new Box(\"a\"));\n b.value.$1");
    CHECK(has(nested, "value"));
    for (const char *broken :
         {"int main() { let p = new $1", "int main() { let p = new $1\n return 0; }",
          "let p = new $1", "int main() { let a = $1", "int main() { let a = -$1",
          "int main() { let a = $1\n return 0; }", "let a = $1\nint main() {}",
          "int main() { let a$1 = ; }", "int main() { let a = new Box<$1",
          "let a = new Box(a$1);\nint main() {}"})
        complete(classes + broken); // the server answers: no crash, no hang
    auto after = complete(classes + "int main() { let p = new \n let b = new Box(1); b.$1");
    CHECK(has(after, "value"));
    auto offered = complete(classes + "int main() { let p = new $1");
    CHECK(has(offered, "Box"));
}

// DECISIONS.md L-7.9: after `new` a class is offered only where its constructor is reachable, as
// private members are only listed where they are.
void constructorsAfterNew() {
    const std::string classes = "class Open { Open() {} }\n"
                                "class Hidden { private Hidden() {} public void f() { } }\n"
                                "class Guarded { protected Guarded() {} }\n";
    auto outside = complete(classes + "int main() { let a = new $1");
    CHECK(has(outside, "Open") && !has(outside, "Hidden") && !has(outside, "Guarded"));
    auto inside = complete(classes + "class Own { private Own() {} public void f() { new $1 } }");
    CHECK(has(inside, "Own") && has(inside, "Open") && !has(inside, "Hidden"));
    auto child = complete(classes + "class Child extends Guarded { public void f() { new $1 } }");
    CHECK(has(child, "Guarded") && !has(child, "Hidden"));
    auto typed = complete(classes + "int main() { let a : $1");
    CHECK(has(typed, "Hidden")); // as a type name it stays
}

// A half written lambda with a return type of several words still completes and has signatures.
void lambdaReturnTypes() {
    const std::string takers = "void take(f : Result<void>()) { }\n"
                               "void all(f : int[](int), n : int) { }\n";
    for (const char *text : {"void main() { let near : int = 1; take(Result<void>() { n$1",
                             "void main() { let near : int = 1; take(Result<void>() { n$1 }); }",
                             "void main() { let near : int = 1; all(int[](a : int) { return n$1"}) {
        auto list = complete(takers + text);
        CHECK(has(list, "near"));
    }
    auto parameter =
        complete(takers + "void main() { all(int[](value : int) { return val$1 }, 1); }");
    CHECK(has(parameter, "value"));
    for (const char *text : {"void main() { all(int[](a : int) { return [a]; }, $1",
                             "void main() { all(int[](a : int) { return [a]; }, $1); }",
                             "void main() { all(int[](a : $1"}) {
        Case c = load({{"main.sqt", takers + text}});
        auto help = c.analysis->signaturesAt(c.file(), c.at(1));
        CHECK(help && !help->signatures.empty() &&
              help->signatures[0].label.starts_with("void all("));
    }
}

void testCompletions() {
    lambdaReturnTypes();
    constructorsAfterNew();
    inferredMembers();
    members();
    builtinMembers();
    errorMembers();
    scopes();
    importNames();
}

} // namespace saqut::language::testing
