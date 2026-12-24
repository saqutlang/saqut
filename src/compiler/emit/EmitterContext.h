// What every part of the HIR emitter shares: the program being read, the module being built, the
// state of the current function and the few helpers that need only those.
#pragma once

#include "compiler/PanicRoots.h"
#include "compiler/ProgramInfo.h"
#include "compiler/emit/FunctionState.h"
#include "frontend/SourceFile.h"
#include "heavyir/Builder.h"

#include <string>
#include <unordered_map>

namespace saqut::compiler::emit {

struct EmitterContext {
    EmitterContext(const TypedProgram &typed, hir::Module &target);

    Ty concrete(Ty type) const { return substitute(type, state.bindings).unshared(); }
    Ty typeOf(const frontend::SyntaxNode &node) const { return concrete(program.types.at(&node)); }
    std::string uniqueName(const std::string &base) {
        return base + "." + std::to_string(++counter);
    }
    // A node is located in its own file (a const may be inlined into a function of another file)
    const frontend::SourceFile &fileOf(const frontend::SyntaxNode &node) const;
    void locate(const frontend::SyntaxNode &node);

    const TypedProgram &program;
    hir::Module &module;
    hir::Builder builder;
    PanicRoots roots{builder};
    FunctionState state;      // valid for the body being emitted
    bool forDebugger = false; // the module is built for --debug
    unsigned counter = 0;     // makes names unique across the module
    unsigned fileId = 0;      // the HIR file of the last located node

  private:
    struct FileEntry {
        const frontend::SourceFile *file = nullptr;
        unsigned hirFile = 0;
    };
    std::unordered_map<uint32_t, FileEntry> files_; // SourceFile id -> the file
};

} // namespace saqut::compiler::emit
