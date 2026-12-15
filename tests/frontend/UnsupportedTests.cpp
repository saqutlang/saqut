// Step 6 tests: out-of-scope syntax must never be accepted silently. Each construct gets a
// diagnostic, recovery skips it, and sibling nodes before and after survive (issue #311).
#include "ParserSupport.h"
#include "TestSupport.h"

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseUnit;

namespace {

bool hasCode(const Parsed &parsed, const char *code) {
    return parsed.codes().find(code) != std::string::npos;
}

// Wraps a construct between two valid declarations; both must survive.
Parsed parseBetween(const std::string &construct) {
    return parseUnit("let before : int = 1;\n" + construct + "\nlet after : int = 2;\n");
}

void checkSkipped(const std::string &construct) {
    Parsed parsed = parseBetween(construct);
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Let), 2u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    CHECK_EQ(parsed.codes().find("UnsupportedSyntax"),
             0u); // the first diagnostic is the unsupported one
}

} // namespace

TEST(unsupported_switch) {
    checkSkipped("switch (a) { case 1: f(); default: g(); }");
    Parsed parsed = parseBetween("switch (a) { case 1: f(); }");
    CHECK_EQ(parsed.count(NodeKind::Call), 0u); // no wrong tree from inside the skipped block
}

TEST(unsupported_foreach) {
    Parsed parsed = parseUnit("for (let x : int in items) { f(x); }\nlet after : int = 2;");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::ForStatement), 1u);
    CHECK_EQ(parsed.count(NodeKind::Call), 1u); // body is kept
    CHECK_EQ(parsed.count(NodeKind::Let), 2u);  // the header declarator and `after`
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    // three-part for stays valid
    CHECK_EQ(parseUnit("for (let i : int = 0; i < 3; i += 1) { }").codes(), std::string(""));
}

TEST(unsupported_interface) {
    checkSkipped("interface Shape { int area(); }");
    checkSkipped("interface Shape;");
}

TEST(unsupported_inheritance_keywords) {
    checkSkipped("virtual int f() { return 1; }");
    checkSkipped("override int f() { return 1; }");
    Parsed extended = parseBetween("class A extends B { a : int; }");
    CHECK(hasCode(extended, "UnsupportedSyntax"));
    CHECK_EQ(extended.count(NodeKind::Class), 1u);
    CHECK_EQ(extended.count(NodeKind::Field), 1u);
    CHECK_EQ(extended.count(NodeKind::Let), 2u);
    Parsed implemented = parseBetween("class A implements I { }");
    CHECK(hasCode(implemented, "UnsupportedSyntax"));
    CHECK_EQ(implemented.count(NodeKind::Let), 2u);
}

TEST(unsupported_generic_declaration) {
    Parsed classDeclaration = parseBetween("class Box<T> { a : int; }");
    CHECK(hasCode(classDeclaration, "UnsupportedSyntax"));
    CHECK_EQ(classDeclaration.count(NodeKind::Class), 1u);
    CHECK_EQ(classDeclaration.count(NodeKind::Let), 2u);
    checkSkipped("T first<T>(items : T[]) { return items[0]; }");
    Parsed method = parseUnit("class A { T get<T>() { } b : int; }");
    CHECK(hasCode(method, "UnsupportedSyntax"));
    CHECK_EQ(method.count(NodeKind::Field), 1u);
    // generic *use* stays legal
    CHECK_EQ(parseUnit("let a : List<int> = new List<int>();").codes(), std::string(""));
}

TEST(unsupported_constructor_declaration) {
    Parsed parsed = parseUnit("class A { A(x : int) { } b : int; }");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Field), 1u);
}

TEST(unsupported_struct_method) {
    Parsed parsed = parseUnit("struct S { a : int; int get() { return a; } b : int; }");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Field), 2u);
}

TEST(unsupported_array_literal) {
    Parsed parsed = parseBetween("let all : int[] = [1, 2, [3]];");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Let), 3u);
    CHECK_EQ(parsed.count(NodeKind::ErrorExpression), 1u);
    CHECK_EQ(parsed.count(NodeKind::Integer),
             2u); // only `1` and `2` from before/after; nothing from the literal
}

TEST(unsupported_weak) {
    Parsed inType = parseBetween("let w : weak Node = n;");
    CHECK(hasCode(inType, "UnsupportedSyntax"));
    CHECK_EQ(inType.count(NodeKind::Let), 3u);
    Parsed inClass = parseUnit("class A { weak next : Node; b : int; }");
    CHECK(hasCode(inClass, "UnsupportedSyntax"));
    CHECK_EQ(inClass.count(NodeKind::Field), 1u);
}

TEST(unsupported_interpolation) {
    Parsed parsed = parseBetween("let s : string = \"value {x}\";");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Let), 3u);
    // escaped braces stay valid
    CHECK_EQ(parseUnit("let s : string = \"value {{x}}\";").codes(), std::string(""));
}

TEST(unsupported_multiline_string) {
    Parsed parsed = parseBetween("let s : string = \"line one\nline two\";");
    CHECK(hasCode(parsed, "UnterminatedString"));
    CHECK(parsed.sink.diagnostics()[0].message.find("multi-line") != std::string::npos);
    CHECK(parsed.count(NodeKind::Let) >= 2u);
}

TEST(unsupported_unsafe) {
    checkSkipped("unsafe { f(); }");
    checkSkipped("unsafe int f() { }");
}

TEST(unsupported_increment_and_decrement) {
    Parsed parsed = parseBetween("i++;");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Let), 2u);
    CHECK(hasCode(parseBetween("--i;"), "UnsupportedSyntax"));
}

TEST(unsupported_char_literal) {
    Parsed parsed = parseBetween("let c : string = 'a';");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Let), 3u);
}

TEST(unsupported_ternary) {
    Parsed parsed = parseBetween("let t : int = a ? 1 : 2;");
    CHECK_EQ(parsed.codes(), std::string("TernaryNotSupported"));
    CHECK_EQ(parsed.count(NodeKind::Let), 3u);
}

TEST(unsupported_reserved_words_everywhere) {
    const char *words[] = {"switch",  "case",       "default", "interface", "virtual", "override",
                           "extends", "implements", "weak",    "static",    "in",      "unsafe"};
    for (const char *word : words) {
        Parsed atStart = parseBetween(std::string(word) + " x;");
        CHECK(hasCode(atStart, "UnsupportedSyntax"));
        CHECK_EQ(atStart.count(NodeKind::Let), 2u);
        Parsed inClass = parseUnit(std::string("class A { ") + word + " x; b : int; }");
        CHECK(hasCode(inClass, "UnsupportedSyntax"));
        CHECK_EQ(inClass.count(NodeKind::Field), 1u);
        // reserved words cannot be variable names
        Parsed asName = parseUnit(std::string("let ") + word + " : int = 1;");
        CHECK(asName.sink.errorCount() >= 1u);
    }
}

TEST(unsupported_never_accepted_silently) {
    // Every out-of-scope construct yields at least one error diagnostic.
    const char *sources[] = {
        "switch (a) { }",
        "for (let x : T in a) { }",
        "interface I { }",
        "class A extends B { }",
        "class A<T> { }",
        "T f<T>() { }",
        "let a : int[] = [1];",
        "let a : weak T = b;",
        "unsafe { }",
        "virtual int f() { }",
        "override int f() { }",
        "i++;",
        "i--;",
        "let c : string = 'a';",
        "let s : string = \"{x}\";",
        "a ? b : c;",
        "let s : string = \"a\nb\";",
        "static int x;",
    };
    for (const char *source : sources) {
        Parsed parsed = parseUnit(source);
        CHECK(parsed.sink.errorCount() >= 1u);
    }
}
