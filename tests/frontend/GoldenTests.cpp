// Step 7 tests: golden files (tokens, trees, diagnostics), dump stability and print-parse round
// trips. Golden files are never updated automatically: run with SAQUT_UPDATE_GOLDEN=1 explicitly
// and report the diff (issue #311).
#include "ParserSupport.h"
#include "TestSupport.h"
#include "frontend/Dump.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseExpressionText;
using saqut::frontend::testing::parseUnit;

namespace {

namespace fs = std::filesystem;

std::string readFile(const fs::path &path, bool *exists = nullptr) {
    std::ifstream stream(path, std::ios::binary);
    if (exists != nullptr)
        *exists = stream.good();
    std::stringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

std::vector<fs::path> sources(const char *directory) {
    std::vector<fs::path> paths;
    std::error_code error;
    for (const auto &entry : fs::directory_iterator(directory, error))
        if (entry.is_regular_file() && entry.path().extension() == ".sqt")
            paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    return paths;
}

bool updateRequested() {
    const char *value = std::getenv("SAQUT_UPDATE_GOLDEN");
    return value != nullptr && std::string(value) == "1";
}

// Compares `actual` with the golden file; writes it only when the update flag is set explicitly.
void checkGolden(const fs::path &golden, const std::string &actual) {
    bool exists = false;
    std::string expected = readFile(golden, &exists);
    if (updateRequested()) {
        if (!exists || expected != actual) {
            std::ofstream(golden, std::ios::binary) << actual;
            std::printf("[UPDATED] %s\n", golden.string().c_str());
        }
        return;
    }
    if (!exists) {
        CHECK_EQ(golden.string(), std::string("<missing golden file>"));
        return;
    }
    CHECK_EQ(golden.filename().string() + "\n" + actual,
             golden.filename().string() + "\n" + expected);
}

bool isExpressionKind(NodeKind kind) {
    switch (kind) {
    case NodeKind::Integer:
    case NodeKind::Double:
    case NodeKind::String:
    case NodeKind::Bool:
    case NodeKind::Null:
    case NodeKind::This:
    case NodeKind::Name:
    case NodeKind::Paren:
    case NodeKind::Unary:
    case NodeKind::Binary:
    case NodeKind::Cast:
    case NodeKind::Call:
    case NodeKind::Member:
    case NodeKind::Index:
    case NodeKind::Propagate:
    case NodeKind::New:
    case NodeKind::StructLiteral:
    case NodeKind::ArrayLiteral:
        return true;
    default:
        return false;
    }
}

} // namespace

TEST(golden_valid_files_tokens_and_trees) {
    std::vector<fs::path> paths = sources("tests/frontend/valid");
    REQUIRE(paths.size() >= 8u);
    for (const fs::path &path : paths) {
        std::string text = readFile(path);
        Parsed parsed = parseUnit(text);
        CHECK_EQ(parsed.sink.diagnostics().size(), 0u);
        fs::path tokens = path, tree = path;
        tokens.replace_extension(".tokens");
        tree.replace_extension(".tree");
        checkGolden(tokens, dumpTokens(*parsed.file));
        checkGolden(tree, dumpSyntaxTree(*parsed.tree.root, parsed.file.get()) + "\n");
    }
}

TEST(golden_invalid_files_diagnostics) {
    std::vector<fs::path> paths = sources("tests/frontend/invalid");
    REQUIRE(paths.size() >= 10u);
    for (const fs::path &path : paths) {
        Parsed parsed = parseUnit(readFile(path));
        CHECK(!parsed.sink.diagnostics().empty());
        fs::path golden = path;
        golden.replace_extension(".diagnostics");
        checkGolden(golden, dumpDiagnostics(parsed.sink, *parsed.file));
    }
}

TEST(golden_dumps_are_stable) {
    // The same input dumps identically on every run, in every dump kind.
    for (const fs::path &path : sources("tests/frontend/valid")) {
        std::string text = readFile(path);
        Parsed first = parseUnit(text);
        Parsed second = parseUnit(text);
        CHECK_EQ(dumpTokens(*first.file), dumpTokens(*second.file));
        CHECK_EQ(dumpSyntaxTree(*first.tree.root, first.file.get()),
                 dumpSyntaxTree(*second.tree.root, second.file.get()));
    }
    for (const fs::path &path : sources("tests/frontend/invalid")) {
        std::string text = readFile(path);
        Parsed first = parseUnit(text);
        Parsed second = parseUnit(text);
        CHECK_EQ(dumpDiagnostics(first.sink, *first.file),
                 dumpDiagnostics(second.sink, *second.file));
    }
}

TEST(golden_token_dump_format) {
    Parsed parsed = parseUnit("let a : int = 5; // c");
    CHECK_EQ(
        dumpTokens(*parsed.file),
        std::string(
            "1:1 Let \"let\"\n1:5 Identifier \"a\"\n1:7 Colon \":\"\n1:9 Int \"int\"\n1:13 Equal "
            "\"=\"\n1:15 IntegerLiteral \"5\"\n1:16 Semicolon \";\"\n1:22 EndOfFile \"\"\n"));
    Parsed text = parseUnit("\"a\\n\"");
    CHECK_EQ(dumpTokens(*text.file),
             std::string("1:1 StringLiteral \"\\\"a\\\\n\\\"\"\n1:6 EndOfFile \"\"\n"));
}

TEST(golden_tree_dump_format) {
    Parsed parsed = parseUnit("a = 1 +\n  2;");
    CHECK_EQ(dumpSyntaxTree(*parsed.tree.root, parsed.file.get()),
             std::string("(SourceUnit 1:1\n  (Assignment 1:1 \"=\"\n    (Name 1:1 \"a\")\n    "
                         "(Binary 1:5 \"+\"\n"
                         "      (Integer 1:5 \"1\")\n      (Integer 2:3 \"2\"))))"));
    CHECK_EQ(dumpSyntaxTreeCompact(*parsed.tree.root),
             std::string("(SourceUnit (Assignment \"=\" (Name \"a\") (Binary \"+\" (Integer \"1\") "
                         "(Integer \"2\"))))"));
}

TEST(golden_print_parse_round_trip_corpus) {
    const char *corpus[] = {
        "a + b * c",
        "-x as byte",
        "a & b == c",
        "a ?? b ?? c",
        "a >> b",
        "a << b >> c",
        "x as<wrap> byte < 3",
        "a as Color < b",
        "f(1, move a, copy b)",
        "a.b.c[1][2](3)",
        "f()? + 1",
        "new List<int>(1)",
        "{a = 1, b = \"x\"}",
        "{}",
        "!~-x",
        "- -x",
        "(a + b) * c",
        "a - b - c",
        "a / b % c",
        "this.x",
        "null",
        "true && false || !c",
        "readFile(path)?.length",
        "a < b == c",
        "x as int as byte",
        "f(g(h(1)))",
        "values[i + 1] * 2",
        "new Box()",
    };
    for (const char *source : corpus) {
        Parsed first = parseExpressionText(source);
        REQUIRE(first.sink.errorCount() == 0u);
        std::string printed;
        REQUIRE(printExpression(*first.tree.root, printed));
        Parsed second = parseExpressionText(printed);
        CHECK_EQ(second.codes(), std::string(""));
        CHECK_EQ(second.shape(), first.shape());
        // printing a second time reaches a fixed point
        std::string again;
        REQUIRE(printExpression(*second.tree.root, again));
        CHECK_EQ(again, printed);
    }
}

TEST(golden_print_parse_round_trip_from_valid_files) {
    size_t checked = 0;
    for (const fs::path &path : sources("tests/frontend/valid")) {
        Parsed parsed = parseUnit(readFile(path));
        for (const SyntaxNode *node : collectNodes(*parsed.tree.root)) {
            std::string printed;
            if (!isExpressionKind(node->kind) || !printExpression(*node, printed))
                continue;
            Parsed reparsed = parseExpressionText(printed);
            CHECK_EQ(reparsed.codes(), std::string(""));
            CHECK_EQ(reparsed.shape(), dumpSyntaxTreeCompact(*node));
            ++checked;
        }
    }
    CHECK(checked > 100u); // a silent empty loop must not pass
}

TEST(golden_printer_rejects_statement_nodes) {
    Parsed lambda = parseExpressionText("bool(a : int) { return a > 1; }");
    std::string printed = "untouched";
    CHECK(!printExpression(*lambda.tree.root, printed));
    CHECK_EQ(printed, std::string(""));
    Parsed handler = parseExpressionText("f() catch e { yield 1; }");
    CHECK(!printExpression(*handler.tree.root, printed));
}
