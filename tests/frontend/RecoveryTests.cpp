// Step 5 tests: error-tolerant parsing. Every input must terminate, keep sibling nodes and avoid
// diagnostic floods (issue #311).
#include "ParserSupport.h"
#include "TestSupport.h"

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseUnit;

namespace {

size_t countTopLevel(const Parsed &parsed, NodeKind kind) {
    size_t total = 0;
    for (const SyntaxNode *child : parsed.tree.root->children)
        total += child->kind == kind ? 1 : 0;
    return total;
}

} // namespace

TEST(recovery_first_function_broken_others_intact) {
    Parsed parsed = parseUnit("int a(x : int) { return x +; }\n"
                              "int b(y : int) { return y; }\n"
                              "int c(z : int) { return z; }\n");
    CHECK_EQ(countTopLevel(parsed, NodeKind::Function), 3u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    CHECK(parsed.sink.errorCount() >= 1u);
    // the broken body is also recovered at declaration level
    Parsed brokenHeader = parseUnit("int a(x : ) { }\nint b() { }\nint c() { }");
    CHECK_EQ(countTopLevel(brokenHeader, NodeKind::Function), 3u);
    Parsed brokenParameters = parseUnit("int a(x : int, ) { }\nint b() { }");
    CHECK_EQ(countTopLevel(brokenParameters, NodeKind::Function), 2u);
}

TEST(recovery_unclosed_brace_at_eof) {
    Parsed parsed = parseUnit("void f() { let a : int = 1;");
    CHECK_EQ(parsed.codes(), std::string("ExpectedToken"));
    CHECK_EQ(parsed.count(NodeKind::Function), 1u);
    CHECK_EQ(parsed.count(NodeKind::Let), 1u);
    CHECK_EQ(parseUnit("class A { a : int;").count(NodeKind::Field), 1u);
    CHECK_EQ(parseUnit("enum E { A, B").count(NodeKind::EnumMember), 2u);
    CHECK_EQ(parseUnit("void f() { if (a) { g();").count(NodeKind::Call), 1u);
}

TEST(recovery_extra_closing_parenthesis) {
    Parsed parsed = parseUnit("let a : int = 1;\n) \nlet b : int = 2;");
    CHECK_EQ(parsed.count(NodeKind::Let), 2u);
    CHECK_EQ(parsed.codes(), std::string("UnexpectedToken"));
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    Parsed braces = parseUnit("let a : int = 1;\n}\nlet b : int = 2;");
    CHECK_EQ(braces.count(NodeKind::Let), 2u);
    CHECK_EQ(braces.codes(), std::string("UnexpectedToken"));
    Parsed inExpression = parseUnit("f(1));\nlet b : int = 2;");
    CHECK_EQ(inExpression.count(NodeKind::Let), 1u);
    CHECK_EQ(inExpression.tree.progressGuardTrips, 0u);
}

TEST(recovery_error_inside_lambda_in_call_argument) {
    Parsed parsed = parseUnit("apply(values, bool(a : int) { return a +; });\nlet b : int = 2;");
    CHECK_EQ(parsed.count(NodeKind::Lambda), 1u);
    CHECK_EQ(parsed.count(NodeKind::Let), 1u); // the following statement survives
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    CHECK(parsed.sink.errorCount() >= 1u);
}

TEST(recovery_broken_class_member) {
    Parsed parsed = parseUnit("class A { a : int; ??? ; b : int; int f() { } }");
    CHECK_EQ(parsed.count(NodeKind::Field) >= 2u, true);
    CHECK_EQ(parsed.count(NodeKind::Method), 1u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    Parsed noType = parseUnit("class A { a = 1; b : int; }");
    CHECK_EQ(noType.count(NodeKind::Field), 2u);
}

TEST(recovery_missing_if_condition) {
    Parsed parsed = parseUnit("if () { f(); }\ng();");
    CHECK_EQ(parsed.codes(), std::string("ExpectedExpression"));
    CHECK_EQ(parsed.count(NodeKind::IfStatement), 1u);
    CHECK_EQ(parsed.count(NodeKind::Call), 2u);
    CHECK_EQ(parseUnit("if (a { f(); }\ng();").count(NodeKind::Call), 2u);
}

TEST(recovery_no_diagnostic_flood) {
    Parsed parsed = parseUnit("let a : int = ;");
    CHECK_EQ(parsed.codes(), std::string("ExpectedExpression")); // exactly one error
    Parsed several = parseUnit("let a : int = + + + ;");
    CHECK(several.sink.diagnostics().size() <= 2u);
    Parsed garbage = parseUnit("a b c d e f g h;");
    CHECK(garbage.sink.diagnostics().size() <= 2u);
    Parsed callGarbage = parseUnit("f(1 2 3 4 5);");
    CHECK(callGarbage.sink.diagnostics().size() <= 2u);
}

TEST(recovery_deep_parentheses_100000) {
    Parsed parsed = parseUnit(std::string(100000, '('));
    CHECK(parsed.codes().find("NestingTooDeep") != std::string::npos);
    CHECK(parsed.sink.diagnostics().size() <= 4u);
    CHECK(parsed.tree.maxDepth <= kMaxNestingDepth + 1);
    Parsed closed = parseUnit(std::string(100000, '(') + "a" + std::string(100000, ')') + ";");
    CHECK(closed.codes().find("NestingTooDeep") != std::string::npos);
}

TEST(recovery_deep_braces_100000) {
    Parsed parsed = parseUnit(std::string(100000, '{'));
    CHECK(parsed.codes().find("NestingTooDeep") != std::string::npos);
    CHECK(parsed.tree.maxDepth <= kMaxNestingDepth + 1);
    std::string nested = "let a : S = ";
    for (int i = 0; i < 50000; ++i)
        nested += "{a = ";
    Parsed structLiterals = parseUnit(nested);
    CHECK(structLiterals.codes().find("NestingTooDeep") != std::string::npos);
}

TEST(recovery_deep_other_recursion) {
    std::string unary(100000, '!');
    CHECK(parseUnit("let a : bool = " + unary + "b;").codes().find("NestingTooDeep") !=
          std::string::npos);
    std::string elseIf = "if (a) { }";
    for (int i = 0; i < 50000; ++i)
        elseIf += " else if (a) { }";
    CHECK(parseUnit(elseIf).codes().find("NestingTooDeep") != std::string::npos);
    std::string noBraces;
    for (int i = 0; i < 50000; ++i)
        noBraces += "if (a) ";
    // every level reports ExpectedBlock, so the sink limit may hide NestingTooDeep: assert the
    // bound itself
    Parsed unbraced = parseUnit(noBraces);
    CHECK(unbraced.tree.maxDepth <= kMaxNestingDepth + 1);
    CHECK(unbraced.sink.errorCount() >= 1u);
    std::string types = "let a : " + std::string(50000, 'L') + "";
    std::string generics = "let a : ";
    for (int i = 0; i < 50000; ++i)
        generics += "L<";
    CHECK(parseUnit(generics).codes().find("NestingTooDeep") != std::string::npos);
    std::string index = "a";
    for (int i = 0; i < 50000; ++i)
        index += "[a";
    CHECK(parseUnit(index).codes().find("NestingTooDeep") != std::string::npos);
    std::string assignmentChain;
    for (int i = 0; i < 50000; ++i)
        assignmentChain += "a ?? ";
    CHECK(parseUnit("let a : int = " + assignmentChain + "b;").codes().find("NestingTooDeep") !=
          std::string::npos);
}

TEST(recovery_depth_limit_boundary) {
    // 250 nested parentheses stay legal, far beyond the limit they error.
    CHECK_EQ(parseUnit("let a : int = " + std::string(250, '(') + "1" + std::string(250, ')') + ";")
                 .codes(),
             std::string(""));
}

TEST(recovery_long_file_5mb) {
    std::string source;
    source.reserve(5 * 1024 * 1024 + 64);
    while (source.size() < 5 * 1024 * 1024)
        source += "let value : int = (1 + 2) * 3;\n";
    Parsed parsed = parseUnit(source);
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK(parsed.tree.root->children.size() > 100000u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
}

TEST(recovery_only_error_tokens) {
    std::string garbage;
    const char symbols[] = "@#$`\\'\"{}()[]<>;:,.?!~^&|%*/+-=";
    unsigned seed = 12345;
    for (int i = 0; i < 20000; ++i) {
        seed = seed * 1103515245u + 12345u;
        garbage += symbols[(seed >> 16) % (sizeof(symbols) - 1)];
        if (i % 7 == 0)
            garbage += ' ';
    }
    Parsed parsed = parseUnit(garbage);
    CHECK(parsed.sink.errorCount() >= 1u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    CHECK(parsed.sink.diagnostics().size() <= 101u); // sink limit
}

TEST(recovery_eof_in_every_context) {
    const char *sources[] = {
        "let",
        "let a",
        "let a :",
        "let a : int =",
        "const",
        "int f(",
        "int f(a",
        "int f(a :",
        "int f(a : int)",
        "int f() {",
        "if",
        "if (",
        "if (a",
        "if (a)",
        "if (a) {",
        "if (a) { } else",
        "while (",
        "for (",
        "for (let i : int = 0;",
        "for (;;",
        "struct",
        "struct S",
        "struct S {",
        "struct S { a",
        "struct S { a :",
        "class",
        "class C {",
        "class C { public",
        "class C { public {",
        "enum",
        "enum E {",
        "enum E { A =",
        "import",
        "import {",
        "import { a",
        "import { a } from",
        "export",
        "export int",
        "a.",
        "a[",
        "f(",
        "f(move",
        "new",
        "new T(",
        "a as",
        "a as<",
        "a as<wrap",
        "{",
        "{a",
        "{a =",
        "f() catch",
        "f() catch e",
        "f() else",
        "x ?",
        "x ? y :",
        "bool(a :",
        "bool(a : int) {",
        "let a : List<",
        "let a : int[",
        "let a : bool(",
        "\"abc",
        "/* abc",
        "0x",
        "1e",
    };
    for (const char *source : sources) {
        Parsed parsed = parseUnit(source);
        CHECK(parsed.sink.errorCount() >= 1u);
        CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    }
}

TEST(recovery_eof_at_every_byte_of_examples) {
    std::error_code error;
    size_t files = 0;
    for (const auto &entry : std::filesystem::directory_iterator("tests/frontend/valid", error)) {
        std::ifstream stream(entry.path(), std::ios::binary);
        std::stringstream buffer;
        buffer << stream.rdbuf();
        std::string source = buffer.str();
        ++files;
        for (size_t length = 0; length <= source.size(); ++length) {
            Parsed parsed = parseUnit(source.substr(0, length));
            if (parsed.tree.progressGuardTrips != 0u) {
                CHECK_EQ(entry.path().filename().string() + " prefix: " + source.substr(0, length),
                         std::string());
                break;
            }
        }
    }
    CHECK(files >= 8u);
}

TEST(recovery_junk_skip_stops_at_new_line) {
    // The junk after `a` is skipped, but the statement on the next line must survive.
    Parsed parsed = parseUnit("a b c\nlet kept : int = 2;");
    CHECK_EQ(parsed.count(NodeKind::Let), 1u);
    CHECK_EQ(parsed.codes(), std::string("ExpectedSemicolon"));
    Parsed nested = parseUnit("void f() { a b c\n let kept : int = 2; }\nvoid g() { }");
    CHECK_EQ(nested.count(NodeKind::Let), 1u);
    CHECK_EQ(countTopLevel(nested, NodeKind::Function), 2u);
}
