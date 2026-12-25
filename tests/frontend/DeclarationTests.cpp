// Step 4 tests: statements, declarations (let/const, function, struct, class, enum, import,
// export), semicolon rules and the #309 example files. Issue #311.
#include "ParserSupport.h"
#include "TestSupport.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseUnit;

TEST(let_multiple_declaration) {
    Parsed parsed = parseUnit("let x : int = 5, y : int = 6, z : int = x + y;");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::Declarator), 3u);
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(SourceUnit (Let (Declarator \"x\" (NamedType \"int\") (Integer \"5\")) (Declarator "
            "\"y\" (NamedType \"int\") (Integer \"6\")) (Declarator \"z\" (NamedType \"int\") "
            "(Binary \"+\" (Name \"x\") (Name \"y\")))))"));
    // a let without an initializer is parsed (semantic checking comes later)
    Parsed bare = parseUnit("let a : int;");
    CHECK_EQ(bare.codes(), std::string(""));
    CHECK_EQ(bare.shape(),
             std::string("(SourceUnit (Let (Declarator \"a\" (NamedType \"int\"))))"));
}

// With an initializer the type may be left out: whether it shows the type is the type checker's
// question (DECISIONS.md L-1.1). Without an initializer there is nothing to take it from.
TEST(let_untyped_with_initializer) {
    Parsed parsed = parseUnit("let a = 5;");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.shape(),
             std::string("(SourceUnit (Let (Declarator \"a\" (Missing) (Integer \"5\"))))"));
    CHECK_EQ(parseUnit("const a = 5;").codes(), std::string(""));
    CHECK_EQ(parseUnit("let a : int = 5, b = 6;").codes(), std::string(""));
    CHECK_EQ(parseUnit("let a = foo(), b = new T(1), c = -1.5;").codes(), std::string(""));
    CHECK_EQ(parseUnit("void f() { for (let i = 0; i < 1; i += 1) {} }").codes(), std::string(""));
}

TEST(let_untyped_diagnostic) {
    CHECK_EQ(parseUnit("let a;").codes(), std::string("MissingTypeAnnotation"));
    CHECK_EQ(parseUnit("let a : int = 5, b;").codes(), std::string("MissingTypeAnnotation"));
    // one diagnostic per position: the missing type comes first
    CHECK_EQ(parseUnit("const a;").codes(), std::string("MissingTypeAnnotation"));
}

// Half written declarations recover: what follows is still parsed.
TEST(let_untyped_recovery) {
    for (const char *broken :
         {"let a = ;", "let p = new ;", "let p = new (;", "let a = -;", "let a = new Box<;"}) {
        Parsed parsed = parseUnit(std::string(broken) + "\nlet after : int = 2;");
        CHECK(!parsed.sink.diagnostics().empty());
        CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
        CHECK(parsed.shape().find("\"after\"") != std::string::npos);
    }
}

TEST(const_uninitialized_diagnostic) {
    CHECK_EQ(parseUnit("const a : int;").codes(), std::string("ConstWithoutInitializer"));
    CHECK_EQ(parseUnit("const a : int = 1;").codes(), std::string(""));
    CHECK_EQ(parseUnit("const a : int = 1, b : int;").codes(),
             std::string("ConstWithoutInitializer"));
    CHECK_EQ(parseUnit("const a : int = 1;").count(NodeKind::Const), 1u);
}

TEST(function_vs_expression) {
    Parsed function = parseUnit("List<int> f() { }");
    CHECK_EQ(function.codes(), std::string(""));
    CHECK_EQ(
        function.shape(),
        std::string(
            "(SourceUnit (Function \"f\" (NamedType \"List\" (NamedType \"int\")) (ParameterList) "
            "(Block)))"));
    Parsed expression = parseUnit("a < b > c;");
    CHECK_EQ(expression.count(NodeKind::Function), 0u);
    CHECK_EQ(expression.codes(), std::string("ComparisonChain"));
    CHECK_EQ(parseUnit("f(x);").count(NodeKind::Function), 0u);
    CHECK_EQ(parseUnit("int[] g(a : int[]) { }").count(NodeKind::Function), 1u);
    CHECK_EQ(parseUnit("void main(args : string[]) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("bool(int) make(x : int) { }").count(NodeKind::Function),
             1u); // a function type as the return type
    CHECK_EQ(parseUnit("Dict<string, List<int>> h() { }").count(NodeKind::Function), 1u);
}

TEST(function_parameter_untyped) {
    Parsed parsed = parseUnit("int f(a, b : int) { }");
    CHECK_EQ(parsed.codes(), std::string("MissingTypeAnnotation"));
    CHECK_EQ(parsed.count(NodeKind::Parameter), 2u);
    CHECK_EQ(parseUnit("int f(a : int) { }").codes(), std::string(""));
}

TEST(function_old_spelling_suggestion) {
    Parsed parsed = parseUnit("fn add(a : int, b : int) : int { return a + b; }");
    CHECK_EQ(parsed.codes(), std::string("LegacyFunctionSyntax"));
    REQUIRE(parsed.sink.diagnostics().size() == 1u);
    CHECK(!parsed.sink.diagnostics()[0].suggestion.empty()); // there is a hint
    CHECK_EQ(parsed.count(NodeKind::Function), 1u);
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(SourceUnit (Function \"add\" (NamedType \"int\") (ParameterList (Parameter \"a\" "
            "(NamedType \"int\")) (Parameter \"b\" (NamedType \"int\"))) (Block (Return (Binary "
            "\"+\" (Name \"a\") (Name \"b\"))))))"));
}

TEST(function_nested_diagnostic) {
    Parsed parsed = parseUnit("void f() { int g(a : int) { return a; } }");
    CHECK_EQ(parsed.codes(), std::string("NestedFunction"));
    CHECK_EQ(parsed.count(NodeKind::Function), 2u); // the tree is still built
    CHECK_EQ(parseUnit("void f() { let g : bool(int) = bool(a : int) { return a > 1; }; }").codes(),
             std::string(""));
}

TEST(export_every_declaration) {
    const char *sources[] = {
        "export int add(a : int, b : int) { return a + b; }",
        "export struct S { a : int; }",
        "export class C { a : int = 1; }",
        "export enum E { A, B }",
        "export let a : int = 1;",
        "export const b : int = 2;",
    };
    for (const char *source : sources) {
        Parsed parsed = parseUnit(source);
        CHECK_EQ(parsed.codes(), std::string(""));
        REQUIRE(parsed.tree.root->children.size() == 1u);
        CHECK(parsed.tree.root->children[0]->exported);
        CHECK_EQ(parsed.tree.root->children[0]->span.begin, 0u); // the span covers `export`
    }
    Parsed plain = parseUnit("int add(a : int) { }");
    CHECK(!plain.tree.root->children[0]->exported);
}

TEST(export_import_before_error) {
    CHECK_EQ(parseUnit("export import { a } from \"x.sqt\";").codes(),
             std::string("InvalidExport"));
    CHECK_EQ(parseUnit("export export int f() { }").codes(), std::string("InvalidExport"));
    CHECK_EQ(parseUnit("export a = 1;").codes().substr(0, 13), std::string("InvalidExport"));
    CHECK_EQ(parseUnit("export;").codes().substr(0, 13), std::string("InvalidExport"));
}

TEST(export_block_inside_error) {
    CHECK_EQ(parseUnit("void f() { export let a : int = 1; }").codes(),
             std::string("MisplacedDeclaration"));
    CHECK_EQ(parseUnit("void f() { struct S { a : int; } }").codes(),
             std::string("MisplacedDeclaration"));
    CHECK_EQ(parseUnit("void f() { enum E { A } }").codes(), std::string("MisplacedDeclaration"));
}

TEST(class_group_blocks) {
    Parsed parsed = parseUnit(
        "class Box { private { id : int = 0; name : string = \"a\"; } public size : float = 1.5; "
        "int area() { return 1; } private int secret() { return 2; } }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::MemberGroup), 1u);
    CHECK_EQ(parsed.count(NodeKind::Field), 3u);
    CHECK_EQ(parsed.count(NodeKind::Method), 2u);
    const SyntaxNode *box = parsed.tree.root->children[0];
    REQUIRE(box->children.size() == 4u);
    CHECK(box->children[0]->access == "private");
    CHECK(box->children[1]->access == "public");
    CHECK(box->children[2]->access == ""); // default private: nothing was written
    CHECK(box->children[3]->access == "private");
    CHECK_EQ(parseUnit("class A { public { a : int; } private { b : int; } }")
                 .count(NodeKind::MemberGroup),
             2u);
    // negative: an access modifier per member inside a group
    CHECK_EQ(parseUnit("class A { public { public a : int; } }").codes(),
             std::string("AccessModifierMisplaced"));
}

TEST(class_same_field_two_times_is_parsed) {
    Parsed parsed = parseUnit("class A { a : int; a : string; private { a : byte; } }");
    CHECK_EQ(parsed.codes(),
             std::string("")); // duplicate names are the semantic checker's job (#313)
    CHECK_EQ(parsed.count(NodeKind::Field), 3u);
}

TEST(class_constructor_and_generic_scope_outside) {
    CHECK_EQ(parseUnit("class A { A(x : int) { } }").codes(),
             std::string("")); // DECISIONS.md L-7.5
    CHECK_EQ(parseUnit("class A { A(x : int) { } }").count(NodeKind::Method), 1u);
    CHECK_EQ(parseUnit("class Box<T> { }").codes(), std::string("")); // DECISIONS.md L-7.7
}

TEST(struct_only_field_method_diagnostic) {
    Parsed parsed = parseUnit("struct S { a : int; b : opt<string>; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::Field), 2u);
    Parsed method = parseUnit("struct S { a : int; int get() { return a; } b : int; }");
    CHECK_EQ(method.codes(), std::string("UnsupportedSyntax"));
    CHECK_EQ(method.count(NodeKind::Field), 2u); // sibling fields are kept
    CHECK_EQ(parseUnit("struct S { a : int = 5; }").codes(), std::string("UnsupportedSyntax"));
    CHECK_EQ(parseUnit("struct S { a : int }").codes(), std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("struct S { }").codes(), std::string(""));
}

TEST(enum_valued) {
    Parsed parsed = parseUnit("enum E { A, B = 2, C, D = 0xFF }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::EnumMember), 4u);
    const SyntaxNode *e = parsed.tree.root->children[0];
    REQUIRE(e->children.size() == 4u);
    CHECK(!e->children[0]->hasValue);
    CHECK(e->children[1]->hasValue);
    CHECK_EQ(e->children[1]->integerValue, 2u);
    CHECK_EQ(e->children[3]->integerValue, 255u);
    CHECK_EQ(parseUnit("enum E { A = \"x\" }").codes(), std::string("InvalidEnumValue"));
    CHECK_EQ(parseUnit("enum E { A = -1 }").codes(), std::string("InvalidEnumValue"));
}

// DECISIONS.md K-165: one comma may follow the last member.
TEST(enum_trailing_comma) {
    Parsed parsed = parseUnit("enum E {\n    A,\n    B = 5, // last\n}");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::EnumMember), 2u);
    CHECK_EQ(parseUnit("enum E { A, }").codes(), std::string(""));
    for (const char *wrong : {"enum E { , }", "enum E { , A }", "enum E { A,, B }",
                              "enum E { A, B,, }", "enum E { A = 1,, }"})
        CHECK_EQ(parseUnit(wrong).codes(), std::string("ExpectedIdentifier"));
}

TEST(enum_empty) {
    Parsed parsed = parseUnit("enum E { }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.shape(), std::string("(SourceUnit (Enum \"E\"))"));
    CHECK_EQ(parseUnit("enum { A }").codes().substr(0, 18), std::string("ExpectedIdentifier"));
}

TEST(import_as) {
    Parsed parsed = parseUnit("import { a, b as B } from \"yol.sqt\";");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.shape(),
             std::string(
                 "(SourceUnit (Import (ImportSpecifier \"a\") (ImportSpecifier \"b\" (Name \"B\")) "
                 "(String \"\\\"yol.sqt\\\"\")))"));
    CHECK_EQ(parseUnit("import { a } from \"x.sqt\";").codes(), std::string(""));
    CHECK_EQ(parseUnit("import { a } \"x.sqt\";").codes().substr(0, 13),
             std::string("ExpectedToken"));
    CHECK_EQ(parseUnit("import { a } from x;").codes().substr(0, 13), std::string("ExpectedToken"));
    CHECK_EQ(parseUnit("void f() { import { a } from \"x\"; }").codes(),
             std::string("MisplacedDeclaration"));
}

TEST(import_star_diagnostic) {
    CHECK_EQ(parseUnit("import * as m from \"x.sqt\";").codes(), std::string("InvalidImport"));
    CHECK_EQ(parseUnit("import m from \"x.sqt\";").codes(), std::string("InvalidImport"));
    Parsed recovery = parseUnit("import * from \"x.sqt\";\nlet a : int = 1;");
    CHECK_EQ(recovery.count(NodeKind::Let), 1u); // the next statement is kept
}

TEST(semicolon_missing_let) {
    Parsed parsed = parseUnit("let a : int = 5\nlet b : int = 6;");
    CHECK_EQ(parsed.codes(), std::string("ExpectedSemicolon"));
    REQUIRE(parsed.sink.diagnostics().size() == 1u);
    // the diagnostic points at the end of the previous token (5): line 1, column 16
    LineColumn at = parsed.file->lineColumn(parsed.sink.diagnostics()[0].span.begin);
    CHECK_EQ(at.line, 1u);
    CHECK_EQ(at.column, 16u);
    CHECK_EQ(parsed.count(NodeKind::Let), 2u); // recovery: the second let is kept
}

TEST(semicolon_missing_return) {
    CHECK_EQ(parseUnit("void f() { return 1 }").codes(), std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("void f() { return }").codes(), std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("void f() { yield 1 }").codes(), std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("void f() { break }").codes(), std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("void f() { a = 1 }").codes(), std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("void f() { g() }").codes(), std::string("ExpectedSemicolon"));
}

TEST(semicolon_extra_warning) {
    Parsed parsed = parseUnit("let a : int = 1;;");
    CHECK_EQ(parsed.codes(), std::string("RedundantSemicolon"));
    REQUIRE(parsed.sink.diagnostics().size() == 1u);
    CHECK(parsed.sink.diagnostics()[0].severity == Severity::Warning);
    CHECK_EQ(parsed.sink.errorCount(), 0u);
    CHECK_EQ(parsed.count(NodeKind::EmptyStatement), 1u);
    CHECK_EQ(parseUnit(";").codes(), std::string("RedundantSemicolon"));
    CHECK_EQ(parseUnit("struct A { a : int; };").codes(), std::string("RedundantSemicolon"));
}

TEST(semicolon_block_after_not_needed) {
    Parsed parsed = parseUnit("if (a) { } while (b) { } for (;;) { } { } int f() { } struct S { a "
                              ": int; } class C { } enum E { A } "
                              "let x : int = 1;");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.tree.root->children.size(), 9u);
}

TEST(semicolon_in_expression_if_requires) {
    Parsed missing = parseUnit("let a : int = if (c) { yield 1; } else { yield 2; }");
    CHECK_EQ(missing.codes(), std::string("ExpectedSemicolon"));
    Parsed present = parseUnit("let a : int = if (c) { yield 1; } else { yield 2; };");
    CHECK_EQ(present.codes(), std::string(""));
    CHECK_EQ(parseUnit("let a : int[] = for (;;) { yield 1; }").codes(),
             std::string("ExpectedSemicolon"));
    CHECK_EQ(parseUnit("let a : int = f() catch e { yield 1; }").codes(),
             std::string("ExpectedSemicolon"));
}

TEST(return_empty_and_valued) {
    Parsed parsed = parseUnit("void f() { return; } int g() { return 1 + 2; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(SourceUnit (Function \"f\" (NamedType \"void\") (ParameterList) (Block (Return))) "
            "(Function \"g\" (NamedType \"int\") (ParameterList) (Block (Return (Binary \"+\" "
            "(Integer \"1\") (Integer \"2\"))))))"));
    CHECK_EQ(parseUnit("return {a = 1};").count(NodeKind::StructLiteral), 1u);
}

TEST(break_continue) {
    Parsed parsed = parseUnit("while (a) { if (b) { break; } continue; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::Break), 1u);
    CHECK_EQ(parsed.count(NodeKind::Continue), 1u);
}

TEST(expression_instruction_side_ineffective_is_parsed) {
    Parsed parsed = parseUnit("a + b; 5; x; f();");
    CHECK_EQ(parsed.codes(),
             std::string("")); // having no side effect is the semantic checker's job
    CHECK_EQ(parsed.count(NodeKind::ExpressionStatement), 4u);
}

TEST(access_specifier_module_at_level_error) {
    Parsed parsed = parseUnit("public int f() { }");
    CHECK_EQ(parsed.codes(), std::string("AccessModifierMisplaced"));
    CHECK_EQ(parsed.count(NodeKind::Function), 1u);
    CHECK_EQ(parseUnit("private let a : int = 1;").codes(), std::string("AccessModifierMisplaced"));
}

TEST(upper_level_free_code) {
    Parsed parsed = parseUnit("let a : int = 1; a += 1; print(a); if (a > 1) { print(a); }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.tree.root->children.size(), 4u);
}

// ---- #309 example files ----

namespace {

std::vector<std::filesystem::path> sourcesIn(const char *directory) {
    std::vector<std::filesystem::path> paths;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator(directory, error))
        if (entry.is_regular_file() && entry.path().extension() == ".sqt")
            paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    return paths;
}

std::string readFile(const std::filesystem::path &path) {
    std::ifstream stream(path, std::ios::binary);
    std::stringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

} // namespace

TEST(example_files_309_error_free) {
    std::vector<std::filesystem::path> paths = sourcesIn("tests/frontend/valid");
    REQUIRE(paths.size() >=
            8u); // the working directory must be the repository root; must not pass silently
    for (const auto &path : paths) {
        Parsed parsed = parseUnit(readFile(path));
        CHECK_EQ(path.filename().string() + ": " + parsed.codes(), path.filename().string() + ": ");
        for (const Diagnostic &diagnostic : parsed.sink.diagnostics())
            if (diagnostic.severity != Severity::Note)
                CHECK(false && "diagnostic present");
        CHECK(!parsed.tree.root->children.empty());
    }
}

TEST(example_files_309_invalid_ones_that_are_diagnostic_gives) {
    std::vector<std::filesystem::path> paths = sourcesIn("tests/frontend/invalid");
    REQUIRE(paths.size() >= 3u);
    for (const auto &path : paths) {
        Parsed parsed = parseUnit(readFile(path));
        CHECK(parsed.sink.errorCount() >= 1u);
    }
}

// DECISIONS.md L-4.7 (#309 round 6): `...name : T[]` only as the last parameter, at most once;
// `...array` only as a call argument; a lambda has no variadic parameter.
TEST(variadic_parameters) {
    Parsed good = parseUnit("int sum(first : int, ...rest : int[]) { return f(...rest); }");
    CHECK_EQ(good.codes(), std::string(""));
    CHECK_EQ(good.count(NodeKind::SpreadArgument), 1u);
    CHECK(good.shape().find("(Parameter \"rest\" ...") != std::string::npos);
    CHECK(good.shape().find("(Parameter \"first\" ...") == std::string::npos);
    CHECK_EQ(parseUnit("void f(...a : int[], b : int) { }").codes(),
             std::string("InvalidVariadic"));
    // the first is not last, the second is one too many
    CHECK_EQ(parseUnit("void f(...a : int[], ...b : int[]) { }").codes(),
             std::string("InvalidVariadic InvalidVariadic"));
    CHECK_EQ(parseUnit("void f(a : int, ...b : int[]) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("void f(...a : int[], ...b : int[], c : int) { }").codes(),
             std::string("InvalidVariadic InvalidVariadic"));
    CHECK_EQ(parseUnit("let x : int[] = ...a;").codes(), std::string("InvalidVariadic"));
    CHECK_EQ(parseUnit("void g() { f(bool(...a : int[]) { return true; }); }").codes(),
             std::string("InvalidVariadic"));
    CHECK(parseUnit("void f(... : int[]) { }").sink.errorCount() >= 1u);
    CHECK_EQ(parseUnit("void g() { f(...a, ...b); }").count(NodeKind::SpreadArgument), 2u);
    CHECK_EQ(parseUnit("let x : double = 1.5; let y : int = a.b.c;").codes(), std::string(""));
    CHECK_EQ(parseUnit("void g() { Point(...p); }").count(NodeKind::Lambda), 0u);
}
