// definitionAt and symbols: one case per kind of name.
#include "Cases.h"

#include <cstdio>
#include <filesystem>

namespace saqut::language::testing {

namespace {

// The definition asked at mark `use` is the name written at mark `declared`.
bool jumps(const Case &c, int use, int declared, const std::string &useFile = "main.sqt",
           const std::string &declaredFile = "main.sqt") {
    auto found = c.analysis->definitionAt(c.file(useFile), c.at(use, useFile));
    return found && found->name.file == &c.file(declaredFile) &&
           found->name.span.begin == c.at(declared, declaredFile);
}

void localsAndShadowing() {
    Case c = load({{"main.sqt", "int $1twice($2n : int) { return $3n + n; }\n"
                                "int main() {\n"
                                "  let $4x : int = $5twice$6(2);\n"
                                "  { let $7x : int = 1; print($8x as string); }\n"
                                "  print($9x as string);\n"
                                "  return 0;\n}\n"}});
    CHECK(c.analysis->problems().empty());
    CHECK(jumps(c, 3, 2));
    CHECK(jumps(c, 5, 1));
    CHECK(jumps(c, 6, 1)); // right behind the name
    CHECK(jumps(c, 8, 7));
    CHECK(jumps(c, 9, 4));
    CHECK(jumps(c, 1, 1));
}

void typesAndMembers() {
    Case c = load({{"main.sqt", "struct $1Point { $2x : int; }\n"
                                "enum Color { $3Red, Green }\n"
                                "class Base { public int $4area() { return 1; } }\n"
                                "class Square extends Base {\n"
                                "  private $5side : int;\n"
                                "  public Square(s : int) { this.$6side = s; }\n"
                                "}\n"
                                "int main() {\n"
                                "  let p : $7Point = {$8x = 1};\n"
                                "  let c : Color = Color.$9Red;\n"
                                "  print(c);\n  return p.x;\n}\n"}});
    CHECK(c.analysis->problems().empty());
    CHECK(jumps(c, 7, 1));
    CHECK(jumps(c, 8, 2));
    CHECK(jumps(c, 9, 3));
    CHECK(jumps(c, 6, 5));
    Case methods = load({{"main.sqt", "class Base { public int $1area() { return 1; } }\n"
                                      "class Square extends Base { }\n"
                                      "int main() { let s : Square = new Square();\n"
                                      "  return s.$2area(); }\n"}});
    CHECK(methods.analysis->problems().empty());
    CHECK(jumps(methods, 2, 1));
}

// `name<Type>(...)` (DECISIONS.md K-157): the name, the written type and the signature help; a half
// written call keeps the rest of the file usable.
void writtenTypeArguments() {
    Case c = load({{"main.sqt", "struct $1Node { x : int; }\n"
                                "T $2same<T>(value : T) { return value; }\n"
                                "int main() {\n"
                                "  let n : Node = $3same<$4Node>({x = 1});\n"
                                "  print(same<int>($5n.x));\n"
                                "  return 0;\n}\n"}});
    CHECK(c.analysis->problems().empty());
    CHECK(jumps(c, 3, 2));
    CHECK(jumps(c, 4, 1));
    CHECK_EQ(c.analysis->referencesAt(c.file(), c.at(2)).size(), 3u);
    CHECK(c.analysis->hoverAt(c.file(), c.at(3)).has_value());
    auto help = c.analysis->signaturesAt(c.file(), c.at(5));
    CHECK(help && !help->signatures.empty());
    Case broken = load({{"main.sqt", "T $1same<T>(value : T) { return value; }\n"
                                     "int main() {\n"
                                     "  let a : int = $2same<int>($3\n"
                                     "  return 0;\n}\n"}});
    CHECK(!broken.analysis->problems().empty());
    CHECK(jumps(broken, 2, 1));
    CHECK(broken.analysis->signaturesAt(broken.file(), broken.at(3)).has_value());
}

void importsLambdasAndBrokenFiles() {
    Case c =
        load({{"main.sqt", "import { $1helper as $2other } from \"lib.sqt\";\n"
                           "int run(f : int(int)) { return f(1); }\n"
                           "int main() {\n"
                           "  let $3base : int = 2;\n"
                           "  return run(int(x : int) { return $4base + x; }) + $5other();\n}\n"},
              {"lib.sqt", "export int $1helper() { return 1; }\n"}});
    CHECK(jumps(c, 1, 1, "main.sqt", "lib.sqt"));
    CHECK(jumps(c, 5, 1, "main.sqt", "lib.sqt"));
    CHECK(jumps(c, 4, 3));
    Case broken = load({{"main.sqt", "int $1one() { return 1; }\n"
                                     "int two() { return $2one() + ; }\n"
                                     "int three() { return true; }\n"}});
    CHECK(jumps(broken, 2, 1));
    bool sawType = false, sawFollowUp = false;
    for (const auto &problem : broken.analysis->problems()) {
        sawType |= problem.message.find("bool") != std::string::npos;
        sawFollowUp |= problem.message.find("main") != std::string::npos;
    }
    CHECK(sawType);      // the other function is still checked
    CHECK(!sawFollowUp); // and no `main` is asked for
}

void noFollowUps() {
    // the broken line swallows the declaration of `kept`: its uses are not reported as unknown
    Case c = load({{"main.sqt", "int main() {\n  let = 1 let kept : int = 2\n  ) ( kept\n"
                                "  return missing;\n}\n"}});
    CHECK(!c.analysis->problems().empty());
    for (const auto &problem : c.analysis->problems())
        CHECK(problem.message.find("unknown name") == std::string::npos);
}

void nothingThere() {
    Case c = load({{"main.sqt", "// $1word\nint main() { print(\"te$2xt\"); return 0; }$3"}});
    for (int mark = 1; mark <= 3; ++mark)
        CHECK(!c.analysis->definitionAt(c.file(), c.at(mark)));
    Case empty = load({{"main.sqt", ""}});
    CHECK(empty.analysis->symbols(empty.file()).empty());
    CHECK(!empty.analysis->definitionAt(empty.file(), 0));
}

// The warnings about code that does nothing or is not needed. Test programs are full of it on
// purpose (a value bound only to be released, an import only to be compiled, a `??` on a value
// that is always there), so they do not count here; the warnings are tested by tests/check.sh.
bool aboutNeedlessCode(frontend::DiagnosticCode code) {
    return code == frontend::DiagnosticCode::UnusedImport ||
           code == frontend::DiagnosticCode::UnusedVariable ||
           code == frontend::DiagnosticCode::UnreachableCode ||
           code == frontend::DiagnosticCode::RedundantNullFallback ||
           code == frontend::DiagnosticCode::NeverNullOptional;
}

// The editor opens the library's own files, and whole programs of the test suite, without noise.
void realFiles() {
    for (const auto &entry : std::filesystem::directory_iterator("std")) {
        auto analysis = Analysis::analyze(entry.path().string(), driver::readSourceFromDisk);
        for (const auto &problem : analysis->problems())
            fprintf(stderr, "%s: %s\n", entry.path().c_str(), problem.message.c_str());
        CHECK(analysis->problems().empty());
    }
    // programs of the sqt suite that compile have nothing to report
    for (const auto &entry : std::filesystem::directory_iterator("tests/sqt")) {
        std::string error;
        auto text = driver::readSourceFromDisk(entry.path().string(), error);
        if (entry.path().extension() != ".sqt" || !text ||
            text->find("ERROR:") != std::string::npos)
            continue;
        // these need the harness of the sqt runner (test modules and primitives)
        std::string stem = entry.path().stem().string();
        if (stem == "foreach_index_std" || stem == "std_primitive_probe" || stem == "foreign_abi" ||
            stem.rfind("thread_watch", 0) == 0 ||
            text->find("from \"netprobe\"") != std::string::npos ||
            text->find("from \"openprobe\"") != std::string::npos ||
            text->find("from \"memprobe\"") != std::string::npos)
            continue;
        auto analysis = Analysis::analyze(entry.path().string(), driver::readSourceFromDisk);
        bool clean = true;
        for (const auto &problem : analysis->problems()) {
            if (aboutNeedlessCode(problem.code)) {
                continue;
            }
            fprintf(stderr, "%s: %s\n", entry.path().c_str(), problem.message.c_str());
            clean = false;
        }
        CHECK(clean);
    }
}

// A late local of a `lock` block is forgotten with the block (it was read after it was freed).
void lateLocalInLock() {
    Case c = load({{"main.sqt", "int main() { let m : mutex<int> = mutex<int>(1);\n"
                                "  lock (m as v) { let late : int; late = v; print(late); }\n"
                                "  for (let i : int = 0; i < 2; i += 1) { }\n  return 0; }\n"}});
    CHECK(c.analysis->problems().empty());
}

void outline() {
    Case c = load({{"main.sqt", "struct P { x : int; }\n"
                                "enum E { A, B }\n"
                                "const limit : int = 3;\n"
                                "class C { public int f() { return 1; } }\n"
                                "export int main() { return 0; }\n"}});
    auto symbols = c.analysis->symbols(c.file());
    CHECK_EQ(symbols.size(), 5u);
    if (symbols.size() != 5)
        return;
    CHECK_EQ(symbols[0].children.size(), 1u);
    CHECK_EQ(symbols[1].children.size(), 2u);
    CHECK_EQ(symbols[2].detail, "const limit : int");
    CHECK_EQ(symbols[3].children.size(), 1u);
    CHECK_EQ(symbols[4].detail, "int main()");
}

// The two names of a walk over a class (DECISIONS.md K-161): definition, hover, uses, completion.
void walkedNames() {
    Case c = load({{"main.sqt", "import { Map } from \"map\";\n"
                                "int main() {\n"
                                "  let m : Map<string, int> = new Map<string, int>();\n"
                                "  for (const $1name : string, $2count : int in m) {\n"
                                "    print($3name + $4count.toString());\n"
                                "    $5;\n"
                                "  }\n"
                                "  return 0;\n}\n"}});
    CHECK(jumps(c, 3, 1));
    CHECK(jumps(c, 4, 2));
    CHECK(jumps(c, 2, 2));
    auto name = c.analysis->hoverAt(c.file(), c.at(3));
    CHECK(name && name->signature == "const name : string");
    auto count = c.analysis->hoverAt(c.file(), c.at(2));
    CHECK(count && count->signature == "const count : int");
    CHECK_EQ(c.analysis->referencesAt(c.file(), c.at(2)).size(), 2u);
    bool sawName = false, sawCount = false;
    for (const Completion &item : c.analysis->completionsAt(c.file(), c.at(5))) {
        sawName = sawName || item.name == "name";
        sawCount = sawCount || item.name == "count";
    }
    CHECK(sawName && sawCount);
}

} // namespace

void testDefinitions() {
    localsAndShadowing();
    typesAndMembers();
    importsLambdasAndBrokenFiles();
    noFollowUps();
    nothingThere();
    outline();
    realFiles();
    lateLocalInLock();
    writtenTypeArguments();
    walkedNames();
}

} // namespace saqut::language::testing
