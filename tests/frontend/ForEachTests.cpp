// Step 10 tests: for-each parsing (`for (const|let name : Type in sequence) { }`), issue #311.
// Type rules (element type match, assignment to `const`) belong to the type stage and are not
// tested here.
#include "ParserSupport.h"
#include "TestSupport.h"

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseUnit;

namespace {

// A loop with a single sibling after it: the sibling must always survive.
Parsed parseWithSibling(const std::string &loop) {
    return parseUnit(loop + "\nlet after : int = 1;\n");
}

void checkRecovered(const std::string &loop, const char *expectedCodes) {
    Parsed parsed = parseWithSibling(loop);
    CHECK_EQ(parsed.codes(), std::string(expectedCodes));
    CHECK_EQ(parsed.count(NodeKind::ForEachStatement), 1u); // the node is built despite the error
    CHECK_EQ(parsed.count(NodeKind::Let), 1u);              // the following statement survives
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
}

} // namespace

TEST(foreach_const_loop) {
    Parsed parsed = parseUnit("for (const e : int in numbers) { f(e); }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.shape(),
             std::string(
                 "(SourceUnit (ForEachStatement \"e\" const (NamedType \"int\") (Name \"numbers\") "
                 "(Block (ExpressionStatement (Call (Name \"f\") (Name \"e\"))))))"));
    CHECK(parsed.tree.root->children[0]->isConst);
}

TEST(foreach_let_loop) {
    Parsed parsed = parseUnit("for (let e : int in numbers) { e = e + 1; }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::ForEachStatement), 1u);
    CHECK(!parsed.tree.root->children[0]->isConst);
    CHECK(parsed.shape().find("\"e\" let") != std::string::npos); // the dump shows the binding kind
    CHECK(parsed.shape().find("const") == std::string::npos);
}

TEST(foreach_as_expression) {
    Parsed parsed = parseUnit("let sq : int[] = for (const e : int in numbers) { yield e * e; };");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::ForEachExpression), 1u);
    CHECK_EQ(parsed.count(NodeKind::ForEachStatement), 0u);
    CHECK_EQ(parsed.count(NodeKind::Yield), 1u);
    // an expression for-each needs the `;` of its declaration like every expression form
    CHECK_EQ(parseUnit("let sq : int[] = for (const e : int in numbers) { yield e; }").codes(),
             std::string("ExpectedSemicolon"));
}

TEST(foreach_nested_and_next_to_classic_for) {
    Parsed parsed = parseUnit(
        "for (const row : int[] in matrix) { for (const cell : int in row) { f(cell); } }\n"
        "for (let i : int = 0; i < 3; i += 1) { g(i); }\n"
        "for (;;) { break; }\n"
        "for (const e : int in numbers) { }");
    CHECK_EQ(parsed.codes(), std::string(""));
    CHECK_EQ(parsed.count(NodeKind::ForEachStatement), 3u);
    CHECK_EQ(parsed.count(NodeKind::ForStatement), 2u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
}

TEST(foreach_complex_types_and_sequences) {
    CHECK_EQ(parseUnit("for (const l : List<int> in lists) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (const m : int[][] in cube) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (const e : int in f(a, b)) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (const e : int in a.b[1].c) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (const e : int in (a)) { }").codes(), std::string(""));
    CHECK_EQ(parseUnit("for (const e : int in get() catch err { yield other; }) { }").codes(),
             std::string(""));
}

TEST(foreach_classic_for_is_not_confused) {
    // `in` only decides when it appears at nesting level 0 before the first `;`.
    Parsed classic = parseUnit("for (let i : int = f(a, b); i < n; i += 1) { }");
    CHECK_EQ(classic.codes(), std::string(""));
    CHECK_EQ(classic.count(NodeKind::ForEachStatement), 0u);
    CHECK_EQ(classic.count(NodeKind::ForStatement), 1u);
    CHECK_EQ(parseUnit("for (let i : int; i < 3; i += 1) { }").count(NodeKind::ForEachStatement),
             0u);
    CHECK_EQ(parseUnit("for (i = 0; i < 3; i += 1) { }").count(NodeKind::ForEachStatement), 0u);
    CHECK_EQ(parseUnit("for (;;) { }").count(NodeKind::ForEachStatement), 0u);
    // a bare `in` outside a for header is still unsupported syntax
    CHECK(parseUnit("in x;").codes().find("UnsupportedSyntax") != std::string::npos);
}

TEST(foreach_break_untyped_variable) {
    checkRecovered("for (const e in numbers) { f(e); }", "ForEachMissingType");
    Parsed parsed = parseUnit("for (const e in numbers) { }");
    REQUIRE(parsed.sink.diagnostics().size() == 1u);
    CHECK_EQ(parsed.sink.diagnostics()[0].message,
             std::string("for-each variable needs a type: e : int"));
    CHECK_EQ(
        parsed.shape(),
        std::string(
            "(SourceUnit (ForEachStatement \"e\" const (Missing) (Name \"numbers\") (Block)))"));
}

TEST(foreach_break_missing_in) {
    checkRecovered("for (const e : int numbers) { f(e); }", "ForEachMissingIn");
    checkRecovered("for (let e : List<int> numbers) { f(e); }", "ForEachMissingIn");
}

TEST(foreach_break_missing_sequence) {
    checkRecovered("for (const e : int in) { f(e); }", "ExpectedExpression");
    Parsed parsed = parseUnit("for (const e : int in) { }");
    CHECK_EQ(parsed.count(NodeKind::ErrorExpression), 1u);
}

TEST(foreach_break_missing_binding) {
    checkRecovered("for (e : int in numbers) { f(e); }", "ForEachMissingBinding");
    Parsed parsed = parseUnit("for (e : int in numbers) { }");
    CHECK(!parsed.tree.root->children[0]->isConst);
    CHECK_EQ(parsed.tree.root->children[0]->text, std::string_view("e"));
}

TEST(foreach_break_index_form) {
    checkRecovered("for (const i, e : int in numbers) { f(e); }", "ForEachIndexNotSupported");
    Parsed parsed = parseUnit("for (let i, e : int in numbers) { }");
    CHECK_EQ(parsed.tree.root->children[0]->text,
             std::string_view("e")); // the element variable is kept
    CHECK(!parsed.tree.root->children[0]->isConst);
}

TEST(foreach_break_missing_closing_parenthesis) {
    checkRecovered("for (const e : int in numbers { f(e); }", "ExpectedToken");
}

TEST(foreach_break_several_mistakes_at_once) {
    // untyped and without `in` and without a sequence: still one node, no crash, no flood
    Parsed parsed = parseWithSibling("for (e) { }");
    CHECK(parsed.sink.diagnostics().size() <= 4u);
    CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    Parsed noBody = parseWithSibling("for (const e : int in numbers)");
    CHECK(noBody.count(NodeKind::ForEachStatement) == 1u);
    CHECK(noBody.sink.errorCount() >= 1u);
}

TEST(foreach_break_end_of_file_everywhere) {
    const char *prefixes[] = {
        "for (const",
        "for (const e",
        "for (const e :",
        "for (const e : int",
        "for (const e : int in",
        "for (const e : int in numbers",
        "for (const e : int in numbers)",
        "for (const e : int in numbers) {",
        "for (let e : List<",
        "for (const i,",
        "for (const i, e",
    };
    for (const char *source : prefixes) {
        Parsed parsed = parseUnit(source);
        CHECK(parsed.sink.errorCount() >= 1u);
        CHECK_EQ(parsed.tree.progressGuardTrips, 0u);
    }
}

TEST(foreach_depth_limit) {
    std::string source;
    for (int i = 0; i < 2000; ++i)
        source += "for (const e : int in a) { ";
    Parsed parsed = parseUnit(source);
    CHECK(parsed.codes().find("NestingTooDeep") != std::string::npos);
    CHECK(parsed.tree.maxDepth <= kMaxNestingDepth + 1);
}
