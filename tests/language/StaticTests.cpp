// `static` members (DECISIONS.md K-188): completion (also in half written code), hover, definition,
// references, outline and signature help.
#include "Cases.h"

#include <cstdio>

namespace saqut::language::testing {

namespace {

const std::string kColor = "class Color {\n"
                           "  public static const $1max : int = 255;\n"
                           "  private static const hidden : int = 1;\n"
                           "  public size : int = 0;\n"
                           "  private static int secret() { return 1; }\n"
                           "  public static Color $2black() { return new Color(); }\n"
                           "  public static int twice(x : int) { return x * 2; }\n"
                           "  public static string twice(x : string) { return x; }\n"
                           "  public int area() { return this.size; }\n"
                           "}\n"
                           "class Box<T> { public static int zero() { return 0; } }\n";

bool has(const std::vector<Completion> &list, const std::string &name) {
    for (const Completion &item : list)
        if (item.name == name)
            return true;
    return false;
}

std::vector<Completion> complete(const std::string &body) {
    Case c = load({{"main.sqt", kColor + body}});
    return c.analysis->completionsAt(c.file(), c.at(9));
}

void completion() {
    const char *broken[] = {
        "int main() { Color.$9\n return 0; }",
        "int main() { Color.$9",
        "int main() { let n : int = Color.$9\n}",
        "int main() { print(Color.$9",
        "int main() { Color.bl$9(); return 0; }",
    };
    for (const char *body : broken) {
        auto list = complete(body);
        bool ok = has(list, "max") && has(list, "black") && has(list, "twice") &&
                  !has(list, "secret") && !has(list, "hidden") && !has(list, "size") &&
                  !has(list, "area");
        if (!ok)
            fprintf(stderr, "no static members for: %s\n", body);
        CHECK(ok);
    }
    auto object = complete("int main() { let c : Color = Color.black(); c.$9\n}");
    CHECK(has(object, "size") && has(object, "area") && !has(object, "black") &&
          !has(object, "max"));
    auto generic = complete("int main() { Box<int>.$9\n}");
    CHECK(has(generic, "zero"));
    Case inside = load({{"main.sqt", "class A { private static int f() { return 1; }\n"
                                     "  public void g() { A.$9 } }\n"}});
    CHECK(has(inside.analysis->completionsAt(inside.file(), inside.at(9)), "f"));
}

void names() {
    Case c = load({{"main.sqt", kColor + "int main() {\n"
                                         "  let a : int = Color.$3max;\n"
                                         "  let c : Color = $4Color.$5black();\n"
                                         "  return Color.$6twice($7\n"
                                         "}\n"}});
    auto max = c.analysis->definitionAt(c.file(), c.at(3));
    CHECK(max && max->name.span.begin == c.at(1));
    auto black = c.analysis->definitionAt(c.file(), c.at(5));
    CHECK(black && black->name.span.begin == c.at(2));
    CHECK(c.analysis->definitionAt(c.file(), c.at(4)).has_value());
    CHECK_EQ(c.analysis->referencesAt(c.file(), c.at(1)).size(), 2u);
    CHECK_EQ(c.analysis->referencesAt(c.file(), c.at(2)).size(), 2u);
    auto hover = c.analysis->hoverAt(c.file(), c.at(3));
    CHECK(hover && hover->signature == "static const Color.max : int");
    auto call = c.analysis->hoverAt(c.file(), c.at(5));
    CHECK(call && call->signature == "public static Color black()");
    auto help = c.analysis->signaturesAt(c.file(), c.at(7));
    CHECK(help && help->signatures.size() == 2);
}

void outline() {
    Case c = load({{"main.sqt", kColor + "int main() { $1Color.black(); return 0; }\n"}});
    auto symbols = c.analysis->symbols(c.file());
    CHECK(!symbols.empty());
    bool constant = false, function = false;
    for (const Symbol &member : symbols.front().children) {
        constant = constant || (member.name == "max" && member.kind == SymbolKind::Constant);
        function = function || (member.name == "black" && member.kind == SymbolKind::Method);
    }
    CHECK(constant && function);
    auto type = c.analysis->hoverAt(c.file(), c.at(1));
    CHECK(type && type->signature.find("public static const max : int;") != std::string::npos);
    CHECK(type && type->signature.find("public static Color black();") != std::string::npos);
}

} // namespace

void testStatics() {
    completion();
    names();
    outline();
}

} // namespace saqut::language::testing
