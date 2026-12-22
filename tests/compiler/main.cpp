// Tests of the two compiler stages as a library (checkProgram / emitProgram, ModuleLoader with a
// source hook): unsaved file contents, one read per path, a movable result, and repeated checks in
// one process with flat memory. Run by ctest (`compiler`).
#include "compiler/Compiler.h"
#include "compiler/TypeTable.h"
#include "driver/ModuleLoader.h"

#include <cstdio>
#include <map>
#include <string>

#ifdef SAQUT_ASAN_BUILD
// from the sanitizer runtime; not every toolchain ships its header
extern "C" size_t __sanitizer_get_current_allocated_bytes();
#else
#include <malloc.h>
#endif

using namespace saqut;

namespace {

int failures = 0, checks = 0;

void check(bool ok, const std::string &what, const std::string &detail = {}) {
    ++checks;
    if (ok)
        return;
    ++failures;
    std::printf("  [FAIL] compiler: %s\n         %s\n", what.c_str(), detail.c_str());
}

size_t allocatedBytes() {
#ifdef SAQUT_ASAN_BUILD
    return __sanitizer_get_current_allocated_bytes();
#else
    struct mallinfo2 info = mallinfo2();
    return info.uordblks + info.hblkhd;
#endif
}

// "Unsaved" files: nothing of them exists on disk. Counts the reads of every path.
struct Editor {
    std::map<std::string, std::string> files;
    std::map<std::string, int> reads;

    driver::SourceReader reader() {
        return [this](const std::string &path, std::string &error) -> std::optional<std::string> {
            ++reads[path];
            auto found = files.find(path);
            if (found != files.end())
                return found->second;
            error = "not open in the editor";
            return std::nullopt;
        };
    }
};

compiler::CheckedProgram checkEntry(Editor &editor, const std::string &entry) {
    frontend::DiagnosticSink sink;
    driver::ModuleLoader loader(sink, editor.reader());
    bool loaded = loader.load(entry);
    check(loaded, "the entry file is read through the hook", loader.entryError());
    return compiler::checkProgram(loader.takeSources(), std::move(sink));
}

std::string messages(const frontend::DiagnosticSink &sink) {
    std::string text;
    for (const frontend::Diagnostic &diagnostic : sink.diagnostics())
        text += std::to_string(diagnostic.span.file) + ":" + std::to_string(diagnostic.span.begin) +
                " " + diagnostic.message + "\n";
    return text;
}

std::string emitted(const compiler::CheckedProgram &checked) {
    if (checked.hasErrors()) {
        check(false, "the program to emit has no errors", messages(checked.diagnostics()));
        return {};
    }
    frontend::DiagnosticSink sink;
    std::unique_ptr<hir::Module> module = compiler::emitProgram(checked, sink);
    check(module != nullptr, "the program is emitted", messages(sink));
    return module ? hir::print(*module) : std::string();
}

// Structs, arrays, opt, enum, generics, a class, a lambda and two files: every kind of
// composite type node.
Editor program() {
    Editor editor;
    editor.files["/unsaved/main.sqt"] = R"(
import { Box, first } from "lib.sqt";
import { Color } from "lib.sqt";
struct Pair<A, B> { a : A; b : B; }
int apply(f : int(int), v : int) { return f(v); }
void main() {
    let boxes : Box[] = [new Box(1), new Box(2)];
    let items : int[] = [3, 4];
    let p : Pair<int, string> = { a = first(items), b = "x" };
    let c : Color = Color.Green;
    let n : opt<int> = null;
    print(apply(int(v : int) { return v + 1; }, p.a));
}
)";
    editor.files["/unsaved/lib.sqt"] = R"(
export enum Color { Red, Green }
export class Box { public value : int = 0; Box(v : int) { this.value = v; } }
export T first<T>(items : T[]) { return items[0]; }
)";
    return editor;
}

void testUnsavedContent() {
    Editor editor = program();
    compiler::CheckedProgram checked = checkEntry(editor, "/unsaved/main.sqt");
    check(!checked.hasErrors(), "an unsaved program checks", messages(checked.diagnostics()));
    check(emitted(checked).find("sqt.apply") != std::string::npos, "and is emitted");
    editor.files["/unsaved/main.sqt"] = "void main() { let x : int = \"text\"; }\n";
    compiler::CheckedProgram edited = checkEntry(editor, "/unsaved/main.sqt");
    check(edited.hasErrors(), "the edited text is what gets checked");
}

void testOneReadPerPath() {
    Editor editor;
    editor.files["/unsaved/main.sqt"] = "import { a } from \"a.sqt\";\n"
                                        "import { b } from \"b.sqt\";\n"
                                        "import { x } from \"missing.sqt\";\n"
                                        "void main() { }\n";
    editor.files["/unsaved/a.sqt"] = "import { b } from \"b.sqt\";\n"
                                     "import { x } from \"./missing.sqt\";\n"
                                     "export void a() { }\n";
    editor.files["/unsaved/b.sqt"] = "import { a } from \"./a.sqt\";\nexport void b() { }\n";
    compiler::CheckedProgram checked = checkEntry(editor, "/unsaved/main.sqt");
    check(checked.hasErrors(), "the missing import is reported");
    check(editor.reads.size() == 4, "four paths are asked for",
          std::to_string(editor.reads.size()));
    for (const auto &[path, count] : editor.reads)
        check(count == 1, path + " is read once", std::to_string(count) + " reads");
}

void testMovableResult() {
    Editor editor = program();
    std::vector<compiler::CheckedProgram> kept;
    kept.push_back(checkEntry(editor, "/unsaved/main.sqt"));
    std::string before = emitted(kept[0]);
    editor.files.clear(); // the result owns its texts
    compiler::CheckedProgram moved = std::move(kept[0]);
    kept.clear();
    check(emitted(moved) == before, "a moved result emits the same HeavyIR");
    size_t types = moved.types().size();
    check(emitted(moved) == before && moved.types().size() == types,
          "emitting leaves the checked result unchanged");
}

// One check and emission; nothing of it survives but the text and the number of type nodes.
std::pair<std::string, size_t> oneRound(Editor &editor) {
    compiler::CheckedProgram checked = checkEntry(editor, "/unsaved/main.sqt");
    std::string text = messages(checked.diagnostics()) + emitted(checked);
    editor.reads.clear();
    return {text, checked.types().size()};
}

void testRepeatedChecks() {
    Editor editor = program();
    const std::pair<std::string, size_t> first = oneRound(editor);
    size_t baseline = 0;
    for (int round = 1; round < 200; ++round) {
        check(oneRound(editor) == first, "round " + std::to_string(round) + " is the same");
        if (round == 9) // one-time tables are built by now
            baseline = allocatedBytes();
    }
    size_t after = allocatedBytes();
    std::printf("compiler tests: %zu type nodes per check, heap after 10 checks %zu bytes, after "
                "200 %zu bytes\n",
                first.second, baseline, after);
    check(after <= baseline + 64 * 1024, "memory stays flat over 190 more checks",
          "grew by " + std::to_string(after - baseline) + " bytes");
}

} // namespace

int main() {
    testUnsavedContent();
    testOneReadPerPath();
    testMovableResult();
    testRepeatedChecks();
    std::printf("compiler tests: %d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
