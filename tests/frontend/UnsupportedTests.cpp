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

// DECISIONS.md L-7.9: an interface holds bodiless method declarations only.
TEST(interface_declaration) {
    Parsed parsed = parseBetween("interface Shape { int area(); string name(x : int); }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::Interface), 1u);
    CHECK_EQ(parsed.count(NodeKind::Method), 2u);
    const SyntaxNode *shape = parsed.tree.root->children[1];
    REQUIRE(shape->children.size() == 2u);
    CHECK(shape->children[0]->children[2]->kind == NodeKind::Missing); // no body
    CHECK_EQ(parsed.count(NodeKind::Let), 2u);
    CHECK_EQ(parseUnit("interface Empty { }").codes(), std::string(""));
}

TEST(interface_errors) {
    Parsed forward = parseBetween("interface Shape;");
    CHECK(forward.sink.errorCount() >= 1u);
    CHECK_EQ(forward.count(NodeKind::Let), 2u);
    Parsed body = parseBetween("interface S { int area() { return 1; } }");
    CHECK(hasCode(body, "UnsupportedSyntax")); // a body is not allowed
    CHECK_EQ(body.count(NodeKind::Let), 2u);
    Parsed field = parseBetween("interface S { x : int; int f(); }");
    CHECK(hasCode(field, "UnsupportedSyntax"));
    CHECK_EQ(field.count(NodeKind::Method), 1u); // the sibling method survives
    CHECK(hasCode(parseUnit("interface S<T> { }"), "UnsupportedSyntax"));
    CHECK(hasCode(parseUnit("interface S extends T { }"), "UnsupportedSyntax"));
    CHECK_EQ(parseUnit("void f() { interface I { } }").codes().substr(0, 20),
             std::string("MisplacedDeclaration"));
}

TEST(inheritance_header) {
    checkSkipped("virtual int f() { return 1; }"); // only class methods take it
    checkSkipped("override int f() { return 1; }");
    Parsed extended = parseBetween("class A extends B implements I, J { a : int; }");
    CHECK_EQ(extended.codes(), std::string(""));
    CHECK_EQ(extended.count(NodeKind::ClassBase), 1u);
    CHECK_EQ(extended.count(NodeKind::ClassInterfaces), 1u);
    CHECK_EQ(extended.count(NodeKind::NamedType), 6u); // B, I, J, int + the two lets
    CHECK_EQ(extended.count(NodeKind::Field), 1u);
    CHECK_EQ(extended.count(NodeKind::Let), 2u);
    CHECK_EQ(parseUnit("class A implements I { }").count(NodeKind::ClassInterfaces), 1u);
    Parsed twoBases = parseBetween("class A extends B, C { a : int; }");
    CHECK(hasCode(twoBases, "UnsupportedSyntax")); // single inheritance
    CHECK_EQ(twoBases.count(NodeKind::Field), 1u);
    CHECK(hasCode(parseUnit("class A implements I extends B { }"), "UnsupportedSyntax"));
}

TEST(class_member_modifiers) {
    Parsed parsed = parseUnit("class A extends B { public virtual string f() { return \"a\"; } "
                              "protected override int g() { return 1; } protected { x : int; } "
                              "A(v : int) { super(v); } }");
    CHECK_EQ(parsed.codes(), std::string(""));
    const SyntaxNode *a = parsed.tree.root->children[0];
    REQUIRE(a->children.size() == 5u); // ClassBase + 4 members
    CHECK(a->children[1]->modifier == "virtual");
    CHECK(a->children[1]->access == "public");
    CHECK(a->children[2]->modifier == "override");
    CHECK(a->children[2]->access == "protected");
    CHECK(a->children[3]->access == "protected");                  // a protected group
    CHECK(a->children[4]->children[0]->kind == NodeKind::Missing); // constructor: no return type
    CHECK_EQ(parsed.count(NodeKind::Super), 1u);
    CHECK(hasCode(parseUnit("class A { virtual x : int; b : int; }"), "UnsupportedSyntax"));
    CHECK(hasCode(parseUnit("class A { override virtual int f() { } }"), "UnsupportedSyntax"));
}

// DECISIONS.md L-7.7, 7.10: generic struct, class and function declarations.
TEST(generic_declarations) {
    Parsed classDeclaration = parseBetween("class Box<T> { a : T; }");
    CHECK_EQ(classDeclaration.codes(), std::string(""));
    CHECK_EQ(classDeclaration.count(NodeKind::TypeParameter), 1u);
    CHECK_EQ(classDeclaration.count(NodeKind::Let), 2u);
    Parsed function = parseBetween("int count<T : Equatable, U>(items : T[]) { return 0; }");
    CHECK_EQ(function.codes(), std::string(""));
    const SyntaxNode *count = function.tree.root->children[1];
    REQUIRE(count->kind == NodeKind::Function && count->children.size() == 4u);
    REQUIRE(count->children[3]->children.size() == 2u);
    CHECK(count->children[3]->children[0]->text == "T");
    CHECK_EQ(count->children[3]->children[0]->children.size(), 1u); // the constraint
    CHECK(count->children[3]->children[1]->children.empty());
    CHECK_EQ(
        parseUnit("struct Pair<A, B> { first : A; second : B; }").count(NodeKind::TypeParameter),
        2u);
    CHECK(parseUnit("struct P<> { }").sink.errorCount() >= 1u);
    CHECK(parseUnit("struct P<A { }").sink.errorCount() >= 1u);
    CHECK_EQ(parseUnit("void f() { T g<T>() { } }").codes().substr(0, 14),
             std::string("NestedFunction"));
}

TEST(unsupported_generic_method) {
    Parsed method = parseUnit("class A { T get<T>() { } b : int; }");
    CHECK(hasCode(method, "UnsupportedSyntax"));
    CHECK_EQ(method.count(NodeKind::Field), 1u);
    // generic *use* stays legal
    CHECK_EQ(parseUnit("let a : List<int> = new List<int>();").codes(), std::string(""));
}

TEST(constructor_declaration) {
    Parsed parsed = parseUnit("class A { A(x : int) { } b : int; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::Field), 1u);
    CHECK_EQ(parsed.count(NodeKind::Method), 1u);
}

TEST(unsupported_struct_method) {
    Parsed parsed = parseUnit("struct S { a : int; int get() { return a; } b : int; }");
    CHECK(hasCode(parsed, "UnsupportedSyntax"));
    CHECK_EQ(parsed.count(NodeKind::Field), 2u);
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
    // still reserved at the start of a statement (class modifiers are only valid in a class)
    const char *words[] = {"virtual", "override", "extends", "implements", "weak",
                           "static",  "in",       "unsafe",  "protected"};
    for (const char *word : words) {
        Parsed atStart = parseBetween(std::string(word) + " x;");
        CHECK(hasCode(atStart, "UnsupportedSyntax"));
        CHECK_EQ(atStart.count(NodeKind::Let), 2u);
    }
    // not a member start: skipped, the sibling field survives
    for (const char *word :
         {"interface", "extends", "implements", "weak", "static", "in", "unsafe", "super"}) {
        Parsed inClass = parseUnit(std::string("class A { ") + word + " x; b : int; }");
        CHECK(hasCode(inClass, "UnsupportedSyntax"));
        CHECK_EQ(inClass.count(NodeKind::Field), 1u);
    }
    // reserved words cannot be variable names
    for (const char *word : {"interface", "virtual", "override", "extends", "implements", "weak",
                             "static", "in", "unsafe", "protected", "super"}) {
        Parsed asName = parseUnit(std::string("let ") + word + " : int = 1;");
        CHECK(asName.sink.errorCount() >= 1u);
    }
}

TEST(switch_words_are_not_names) {
    for (const char *word : {"switch", "case", "default"}) {
        Parsed asName = parseUnit(std::string("let ") + word + " : int = 1;");
        CHECK(asName.sink.errorCount() >= 1u);
    }
}

TEST(unsupported_never_accepted_silently) {
    // Every out-of-scope construct yields at least one error diagnostic.
    const char *sources[] = {
        "interface I;",
        "interface I { int f() { } }",
        "class A extends B, C { }",
        "class A<> { }",
        "T f<T() { }",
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

// Each reserved word says what to write instead, at every place that rejects it.
TEST(reserved_word_hints) {
    auto hintOf = [](const std::string &source) {
        Parsed parsed = parseUnit(source);
        for (const Diagnostic &diagnostic : parsed.sink.diagnostics())
            if (diagnostic.code == DiagnosticCode::UnsupportedSyntax)
                return diagnostic.suggestion;
        return std::string("no diagnostic");
    };
    const std::pair<const char *, const char *> statics[] = {
        {"static int x;", "`static` marks a member of a class"},
        {"static int f() { }", "`static` marks a member of a class"},
        {"export static int f() { }", "`static` marks a member of a class"},
        {"void f() { static let a : int = 1; }", "`static` marks a member of a class"},
        {"class A { static x : int; }", "write `static const`"},
        {"class A { static let x : int = 1; }", "write `static const`"},
        {"struct S { static x : int; }", "a struct has no `static` members"},
        {"interface I { static int f(); }", "an interface has no `static` members"},
        {"class A { virtual static int f() { } }", "remove `virtual`"},
        {"class A { static override int f() { } }", "remove `virtual`"},
        {"class A { static struct S { } }", "`static` is written before"}};
    for (const auto &[source, start] : statics)
        CHECK(hintOf(source).starts_with(start));
    for (const char *source :
         {"class A { public static int f() { } }", "class A { public { static int f() { } } }",
          "class A { static const n : int = 1; }"})
        CHECK_EQ(parseUnit(source).sink.errorCount(), 0u);
    const std::pair<const char *, const char *> words[] = {
        {"virtual int f() { }", "`virtual` and `override`"},
        {"override int f() { }", "`virtual` and `override`"},
        {"protected x : int;", "`protected` is"},
        {"extends A;", "`extends` is"},
        {"implements A;", "`implements` is"},
        {"class A { interface I { } }", "an interface is"},
        {"class A { super(); }", "`super(...);` is"},
        {"weak x;", "a weak reference"},
        {"class A { weak next : A; }", "a weak reference"},
        {"in x;", "`in` belongs"},
    };
    for (const auto &[source, start] : words)
        CHECK(hintOf(source).starts_with(start));
    CHECK_EQ(hintOf("let w : weak Node = n;"),
             std::string("write the type as `weak<Node>`, not `weak Node`"));
    CHECK_EQ(hintOf("unsafe { }"), std::string(""));
    CHECK_EQ(hintOf("class A { T get<T>() { } }"), std::string(""));
}

// A word the language has is only misplaced; `unsafe` has no construct.
TEST(reserved_word_messages) {
    auto messageOf = [](const std::string &source) {
        Parsed parsed = parseUnit(source);
        for (const Diagnostic &diagnostic : parsed.sink.diagnostics())
            if (diagnostic.code == DiagnosticCode::UnsupportedSyntax)
                return diagnostic.message;
        return std::string("no diagnostic");
    };
    const std::pair<const char *, const char *> misplaced[] = {
        {"virtual int f() { }", "virtual"},
        {"override int f() { }", "override"},
        {"protected x : int;", "protected"},
        {"extends A;", "extends"},
        {"implements A;", "implements"},
        {"class A { interface I { } }", "interface"},
        {"class A { super(); }", "super"},
        {"weak x;", "weak"},
        {"in x;", "in"},
        {"static x;", "static"},
    };
    for (const auto &[source, word] : misplaced)
        CHECK_EQ(messageOf(source),
                 "`" + std::string(word) + "` cannot be written here; the construct is skipped");
    for (const char *word : {"unsafe"})
        CHECK_EQ(messageOf(std::string(word) + " x;"),
                 "`" + std::string(word) +
                     "` is reserved and not supported yet; the construct is skipped");
    CHECK_EQ(messageOf("let w : weak Node = n;"),
             std::string("the type is written `weak<Node>`; the modifier is ignored"));
}
