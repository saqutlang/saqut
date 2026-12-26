// The compiler entry points (issue #312), two stages: checkProgram (syntax trees -> typed program
// and diagnostics) and emitProgram (error free typed program -> HeavyIR).
#pragma once

#include "frontend/Diagnostic.h"
#include "frontend/SourceFile.h"
#include "frontend/SyntaxTree.h"
#include "heavyir/HIR.h"

#include <memory>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

struct TypedProgram; // ProgramInfo.h
class TypeTable;     // TypeTable.h

// One parsed file (DECISIONS.md K-45: one file is one module).
struct SourceModule {
    const frontend::SourceFile *file = nullptr;
    const frontend::SyntaxNode *unit = nullptr;
    // Set when the tree has skipped bodies to parse on use (a standard module).
    frontend::SyntaxTree *tree = nullptr;
    // A file of the embedded standard library (std/*.sqt, DECISIONS.md K-78): it may define
    // members (`self` parameter) and call hidden primitives; no other file may.
    bool isStandard = false;
    std::string importedAt; // ModuleScope::importedAt
    // Import node -> index of the imported file in the module list. An import whose file could
    // not be read is absent (the loader reported it).
    std::unordered_map<const frontend::SyntaxNode *, size_t> imports;
};

// The parsed files of one program. Files and trees live behind pointers, so the modules stay valid
// when the set is moved.
struct SourceSet {
    std::vector<std::unique_ptr<frontend::SourceFile>> files; // a span's file id is the index
    std::vector<std::unique_ptr<frontend::SyntaxTree>> trees;
    std::vector<SourceModule> modules; // [0] is the entry file
    // The file a diagnostic points into (SourceSpan::file); null for an unknown id.
    const frontend::SourceFile *fileById(uint32_t id) const {
        return id < files.size() ? files[id].get() : nullptr;
    }
};

struct CheckOptions {
    // Editor checking (DECISIONS.md K-136): trees with syntax errors are checked as far as they
    // go, follow-up errors of broken places are dropped and `main` is not required.
    bool editor = false;
    // Also report the warnings of the type checker (an ignored `Result`), for the entry file. An
    // editor check always does; `check`, `run` and `build` ask (DECISIONS.md K-165).
    bool warnings = false;
    // `check` (any file may be looked at): no `main` is needed, and the warnings of the imported
    // files of the user are reported too, never those of the standard library.
    bool wholeFileSet = false;
    // `run` and `build`: a program with errors shows its errors without these warnings.
    bool warningsNeedCleanProgram = false;
    // Check a function of the standard library only when the program reaches it (most of it is
    // never used). `run`, `build` and `check` ask; an editor looks at every body.
    bool lazyStandard = false;
};

// The result of a check: everything the typed program points into, and the diagnostics.
class CheckedProgram {
  public:
    CheckedProgram(CheckedProgram &&) noexcept;
    CheckedProgram &operator=(CheckedProgram &&) noexcept;
    ~CheckedProgram();

    const SourceSet &sources() const { return sources_; }
    const TypedProgram &program() const { return *program_; }
    const TypeTable &types() const { return *types_; }
    const frontend::DiagnosticSink &diagnostics() const { return diagnostics_; }
    bool hasErrors() const { return diagnostics_.errorCount() > 0; }

  private:
    CheckedProgram(SourceSet sources, frontend::DiagnosticSink diagnostics);
    friend CheckedProgram checkProgram(SourceSet sources, frontend::DiagnosticSink diagnostics,
                                       CheckOptions options);

    SourceSet sources_;
    std::unique_ptr<TypeTable> types_;
    std::unique_ptr<TypedProgram> program_;
    frontend::DiagnosticSink diagnostics_;
};

// Type checks the files. `diagnostics` holds what loading reported: with an error there (a file
// that did not parse) nothing is type checked, unless `options.editor` is set.
CheckedProgram checkProgram(SourceSet sources, frontend::DiagnosticSink diagnostics,
                            CheckOptions options = {});

// HeavyIR of a checked program without errors (std::logic_error otherwise). Null on an internal
// compiler error, which is reported to `sink`. `forDebugger`: the module is built for --debug.
std::unique_ptr<hir::Module> emitProgram(const CheckedProgram &checked,
                                         frontend::DiagnosticSink &sink, bool forDebugger = false);

} // namespace saqut::compiler
