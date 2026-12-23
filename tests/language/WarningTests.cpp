// The warning for a `Result` that is thrown away: where it appears, where it does not, its place
// among the errors and its hint. An editor check has the same warnings as `saqut check`.
#include "Cases.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace saqut::language::testing {

namespace {

using frontend::Diagnostic;
using frontend::DiagnosticCode;
using frontend::Severity;

const std::string kWork = "Result<void> work() { return; }\n"
                          "Result<int> count() { return 1; }\n";

std::vector<Diagnostic> ignored(const Case &program) {
    std::vector<Diagnostic> found;
    for (const Diagnostic &problem : program.analysis->problems())
        if (problem.code == DiagnosticCode::IgnoredResult)
            found.push_back(problem);
    return found;
}

// The texts the warnings of `source` point at; the program must have no error.
std::vector<std::string> warned(const std::string &source) {
    Case program = load({{"main.sqt", source}});
    std::vector<std::string> texts;
    for (const Diagnostic &problem : program.analysis->problems()) {
        if (problem.severity == Severity::Error) {
            printf("unexpected error: %s\n", problem.message.c_str());
            CHECK(false);
        }
    }
    for (const Diagnostic &warning : ignored(program)) {
        CHECK(warning.severity == Severity::Warning);
        texts.emplace_back(program.file().text().substr(warning.span.begin,
                                                        warning.span.end - warning.span.begin));
    }
    return texts;
}

using Texts = std::vector<std::string>;

void testReported() {
    CHECK_EQ(warned(kWork + "void main() { work(); count(); }"), (Texts{"work()", "count()"}));
    CHECK_EQ(warned(kWork + "void main() { (work()); }"), (Texts{"work()"}));
    // blocks, loops, a `for` header, `if`, `switch`, a `catch` block
    CHECK_EQ(warned(kWork + "void main() { if (true) { work(); } else { count(); } }").size(), 2u);
    CHECK_EQ(warned(kWork + "void main() { while (false) { work(); } "
                            "for (let i : int = 0; i < 1; i += 1) { count(); } "
                            "for (const x : int in [1]) { work(); } }")
                 .size(),
             3u);
    CHECK_EQ(warned(kWork + "void main() { for (work(); false; count()) { } }").size(), 2u);
    CHECK_EQ(
        warned(kWork + "void main() { switch (1) { case 1: { work(); } default: { } } }").size(),
        1u);
    CHECK_EQ(warned(kWork + "void main() { work() catch e { count(); }; }"), (Texts{"count()"}));
    // methods: own, `this.`, through a chain, an interface, an array element
    std::string classes = "interface Job { Result<void> run(); }\n"
                          "class A implements Job { public Result<void> run() { return; } "
                          "public void both() { this.run(); } }\n"
                          "class B { public a : A = new A(); }\n"
                          "void go(j : Job) { j.run(); }\n"
                          "void main() { let b : B = new B(); b.a.run(); go(b.a); b.a.both(); "
                          "let all : A[] = [b.a]; all[0].run(); }";
    CHECK_EQ(warned(classes), (Texts{"this.run()", "j.run()", "b.a.run()", "all[0].run()"}));
    // a function-typed parameter, a lambda body, a generic function and its instances
    CHECK_EQ(warned(kWork + "void call(f : Result<void>()) { f(); }\n"
                            "void run(f : void()) { f(); }\n"
                            "void main() { run(void() { work(); }); }"),
             (Texts{"f()", "work()"}));
    CHECK_EQ(warned(kWork + "T same<T>(x : T) { work(); return x; }\n"
                            "void main() { let a : int = same(1); let s : string = same(\"\"); }")
                 .size(),
             1u);
    CHECK_EQ(warned("T same<T>(x : T) { return x; }\n" + kWork + "void main() { same(count()); }"),
             (Texts{"same(count())"}));
    // a built-in and a standard library call
    CHECK_EQ(warned("void main() { int.parse(\"1\"); }"), (Texts{"int.parse(\"1\")"}));
    CHECK_EQ(warned("import { write } from \"stdout\";\nvoid main() { write(\"a\"); }").size(), 1u);
}

void testNotReported() {
    const char *quiet[] = {
        "Result<void> f() { work()?; count()?; return; } void main() { }",
        "void main() { work() catch e { }; count() catch e { yield 0; }; }",
        "void main() { let a : int = count() catch e { yield 0; }; "
        "let r : Result<int> = count(); r = count(); }",
        "Result<int> f() { return count(); } void main() { }",
        "void take(r : Result<int>) { } void main() { take(count()); }",
        "void main() { let r : Result<int> = count(); r; let n : int = count() ?? 0; }",
        "int one() { return 1; } void none() { } void main() { one(); none(); print(1); }",
        "void main() { int.parse(\"1\") ?? 0; }",
    };
    for (const char *source : quiet)
        CHECK_EQ(warned(kWork + source), Texts{});
}

std::string hintOf(const std::string &source) {
    Case program = load({{"main.sqt", source}});
    std::vector<Diagnostic> found = ignored(program);
    CHECK_EQ(found.size(), 1u);
    return found.empty() ? std::string() : found[0].suggestion;
}

void testHints() {
    std::string inMain = hintOf(kWork + "void main() { work(); }");
    CHECK(inMain == "handle the failure with `work(...) catch e { ... };` "
                    "(`?` needs a function that returns a Result)");
    std::string inResult = hintOf(kWork + "Result<void> f() { count(); return; } void main() { }");
    CHECK(inResult == "pass the failure up with `count(...)?;` or handle it with "
                      "`count(...) catch e { yield fallback; };`");
}

// `?` is offered inside a lambda that returns a Result.
void testLambdaHint() {
    std::string hint = hintOf(kWork + "void take(f : Result<void>()) { }\n"
                                      "void main() { take(Result<void>() { work(); return; }); }");
    CHECK(hint.starts_with("pass the failure up with `work(...)?;`"));
}

void testAmongErrors() {
    Case program = load({{"main.sqt", kWork + "void main() {\n work();\n missing = 1;\n count();\n"
                                              " other = 1;\n work();\n}\n"}});
    std::vector<DiagnosticCode> codes;
    for (const Diagnostic &problem : program.analysis->problems())
        codes.push_back(problem.code);
    DiagnosticCode warning = DiagnosticCode::IgnoredResult;
    DiagnosticCode error = DiagnosticCode::UndefinedName;
    CHECK(codes == (std::vector<DiagnosticCode>{warning, error, warning, error, warning}));
}

// More warnings than the limit holds must not push an error out.
void testLimit() {
    std::string body;
    for (int i = 0; i < 150; ++i)
        body += " work();\n";
    Case program = load({{"main.sqt", kWork + "void main() {\n" + body + " missing = 1;\n}\n"}});
    const std::vector<Diagnostic> &all = program.analysis->problems();
    CHECK_EQ(all.size(), frontend::DiagnosticSink::kDefaultLimit);
    CHECK_EQ(std::count_if(all.begin(), all.end(),
                           [](const Diagnostic &d) { return d.severity == Severity::Error; }),
             1);
}

// The parser's warnings are reported while loading: they give way to the checker's error and are
// no syntax error that would hide a name error.
void testParserWarnings() {
    std::string many;
    for (int i = 0; i < 110; ++i)
        many += ";;\n";
    for (const char *wrong : {"let a : int = \"x\";", "missing = 1;"}) {
        Case program = load({{"main.sqt", "void main() {\n" + many + wrong + "\n}\n"}});
        const std::vector<Diagnostic> &all = program.analysis->problems();
        CHECK_EQ(all.size(), frontend::DiagnosticSink::kDefaultLimit);
        CHECK_EQ(std::count_if(all.begin(), all.end(),
                               [](const Diagnostic &d) { return d.severity == Severity::Error; }),
                 1);
    }
    Case one = load({{"main.sqt", "void main() { ;; missing = 1; }"}});
    CHECK(std::any_of(one.analysis->problems().begin(), one.analysis->problems().end(),
                      [](const Diagnostic &d) { return d.code == DiagnosticCode::UndefinedName; }));
}

void testImported() {
    std::string library = "export Result<void> work() { return; }\n"
                          "export void inside() { work(); }\n";
    Case program = load({{"main.sqt", "import { work } from \"lib.sqt\";\n"
                                      "void main() { work(); }\n"},
                         {"lib.sqt", library}});
    std::vector<Diagnostic> found = ignored(program);
    CHECK_EQ(found.size(), 1u);
    if (!found.empty())
        CHECK_EQ(found[0].span.file, program.file().id());
    Case own = load({{"main.sqt", library + "void main() { }"}});
    CHECK_EQ(ignored(own).size(), 1u);
}

} // namespace

void testWarnings() {
    testReported();
    testNotReported();
    testHints();
    testLambdaHint();
    testAmongErrors();
    testLimit();
    testParserWarnings();
    testImported();
}

} // namespace saqut::language::testing
