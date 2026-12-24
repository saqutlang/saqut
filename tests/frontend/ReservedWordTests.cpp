// DECISIONS.md K-150: the words kept for later. Reserved where a name can be written bare, free
// where it is only reached through a dot; one diagnostic per use.
#include "ParserSupport.h"
#include "TestSupport.h"
#include "frontend/Token.h"

#include <string>
#include <utility>

using namespace saqut::frontend;
using saqut::frontend::testing::Parsed;
using saqut::frontend::testing::parseUnit;

namespace {

const char *const kWords[] = {"is",       "match",  "union",      "abstract", "constructor",
                              "async",    "await",  "try",        "throw",    "finally",
                              "operator", "typeof", "instanceof", "macro",    "defer"};

// "message | hint" of every error.
std::string errorsOf(const std::string &source) {
    std::string all;
    Parsed parsed = parseUnit(source);
    for (const Diagnostic &diagnostic : parsed.sink.diagnostics())
        all += diagnostic.message + " | " + diagnostic.suggestion + "\n";
    return all;
}

std::string skipped(const std::string &word, const std::string &hint) {
    return "`" + word + "` is reserved and not supported yet; the construct is skipped | " + hint +
           "\n";
}

const std::string kExceptions =
    "there are no exceptions: a function that can fail returns a `Result<T>` and says `return "
    "Error(\"...\");`; its caller passes the failure on with `?` or handles it with `catch e { "
    "... }`";
const std::string kSwitch = "`switch` chooses by a value: `switch (n) { case 1: print(\"one\"); "
                            "default: print(\"other\"); }`";
const std::string kConstructor =
    "a constructor has the name of its class: `class Point { public Point() { } }`";
const std::string kAsync = "there is no `async`/`await`: `spawn work(results);` starts a function "
                           "beside this one, and its result comes back over a `channel<int>`";
const std::string kUnion = "there are no union types: give the shapes one `interface` and write a "
                           "class for each; an `enum` holds names only, no data";
const std::string kAbstract = "there are no abstract classes: declare the methods in an "
                              "`interface`, or give the base class a `virtual` method";
const std::string kTypeTest =
    "there is no type test: a value has the type written in its declaration; to act differently "
    "per class, call an `interface` or `virtual` method";
const std::string kOperator = "operators cannot be overloaded: write a method with a name, "
                              "`public int plus(other : int) { ... }`";
const std::string kDefer =
    "there is no `defer`: write the cleanup call before every `return` (a `?` returns too)";
const std::string kMacro = "there are no macros: write a function";

} // namespace

TEST(later_words_are_reserved_spellings_only) {
    for (const char *word : kWords) {
        CHECK(isReservedKeyword(keywordKind(word)));
        std::string upper = word;
        upper[0] = static_cast<char>(upper[0] - 'a' + 'A');
        CHECK(keywordKind(upper) == TokenKind::Identifier);
        CHECK(keywordKind(std::string(word) + "x") == TokenKind::Identifier);
        CHECK(keywordKind("_" + std::string(word)) == TokenKind::Identifier);
    }
    for (const char *word : {"type", "data", "get", "set", "out", "var", "def", "func", "island",
                             "matches", "tryAgain"})
        CHECK(keywordKind(word) == TokenKind::Identifier);
}

TEST(later_word_as_a_bare_name_is_one_error) {
    for (const std::string word : kWords) {
        const std::string expected = "`" + word + "` is a reserved word and cannot be a name | " +
                                     "the word is reserved: choose another name\n";
        const std::string sources[] = {
            "int f() { let " + word + " : int = 1; " + word + " += 1; return " + word + "; }",
            "const " + word + " : int = 1;",
            "int f(" + word + " : int) { return " + word + "; }",
            "int " + word + "() { return 1; }",
            "class " + word + " { }",
            "struct " + word + " { x : int; }",
            "enum " + word + " { a }",
            "interface " + word + " { }",
            "import { " + word + " } from \"a.sqt\";",
            "import { a as " + word + " } from \"a.sqt\";",
            "void f() { for (const " + word + " : int in a) { print(" + word + "); } }",
            "void f() { g(int(" + word + " : int) { return " + word + "; }); }",
            "void f() { g() catch " + word + " { print(" + word + "); }; }",
            "class A { void m(" + word + " : int) { print(" + word + "); } }",
        };
        for (const std::string &source : sources)
            CHECK_EQ(errorsOf(source), expected);
    }
}

TEST(later_word_as_a_member_is_free) {
    for (const std::string word : kWords) {
        const std::string sources[] = {
            "class A { " + word + " : int; }",
            "class A { public " + word + " : int = 1; }",
            "class A { public bool " + word + "(a : int) { return true; } }",
            "class A { public { opt<int> " + word + "() { return null; } } }",
            "class A { int[] " + word + "() { return []; } }",
            "interface A { bool " + word + "(); }",
            "struct S { a : int; " + word + " : int; }",
            "enum K { " + word + ", other }",
            "enum K { other, " + word + " }",
            "void f() { x." + word + "(1); this." + word + " = x." + word + "; }",
            "void f() { let p : P = {" + word + " = 1}; let q : P = {a = 2, " + word + " = g()}; }",
        };
        for (const std::string &source : sources)
            CHECK_EQ(errorsOf(source), std::string(""));
    }
}

TEST(later_word_constructs) {
    const std::pair<const char *, std::string> cases[] = {
        {"void f() { try { g(); } catch e { } }", skipped("try", kExceptions)},
        {"void f() { try { g(); } catch (e) { } catch e { } }", skipped("try", kExceptions)},
        {"void f() { throw Error(\"x\"); }", skipped("throw", kExceptions)},
        {"void f() { finally { g(); } }", skipped("finally", kExceptions)},
        {"void f() { match (x) { case 1: g(); } }", skipped("match", kSwitch)},
        {"void f() { let a : int = match (x) { y }; }", skipped("match", kSwitch)},
        {"class A { constructor() { } }", skipped("constructor", kConstructor)},
        {"class A { public constructor(a : int) { } }", skipped("constructor", kConstructor)},
        {"async void f() { }", skipped("async", kAsync)},
        {"class A { async void f() { } }", skipped("async", kAsync)},
        {"void f() { await g(); }", skipped("await", kAsync)},
        {"void f() { let a : int = await g(); }", skipped("await", kAsync)},
        {"union U { a : int; }", skipped("union", kUnion)},
        {"abstract class A { public abstract void f(); }", skipped("abstract", kAbstract)},
        {"class A { abstract void f(); }", skipped("abstract", kAbstract)},
        {"void f() { if (x is int) { } }", skipped("is", kTypeTest)},
        {"void f() { if (x is null) { } }", skipped("is", kTypeTest)},
        {"void f() { if (x instanceof Box<int>) { } }", skipped("instanceof", kTypeTest)},
        {"void f() { let s : string = typeof x; }", skipped("typeof", kTypeTest)},
        {"class A { public operator +(b : A) : A { return b; } }", skipped("operator", kOperator)},
        {"void f() { defer g(); }", skipped("defer", kDefer)},
        {"macro twice(x) { x; }", skipped("macro", kMacro)},
    };
    for (const auto &[source, expected] : cases)
        CHECK_EQ(errorsOf(source), expected);
}

TEST(later_word_bare_use_of_a_member_names_this) {
    CHECK_EQ(errorsOf("class A { match : int; public A() { match = 1; } }"),
             skipped("match", kSwitch + "; the member is reached as `this.match`"));
}
