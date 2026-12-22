// EmitterContext: see EmitterContext.h.
#include "compiler/emit/EmitterContext.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::SyntaxNode;

EmitterContext::EmitterContext(const TypedProgram &typed, hir::Module &target)
    : program(typed), module(target), builder(target) {
    for (const auto &scope : program.modules)
        files_[scope->file->id()] = {scope->file, builder.addFile(scope->file->name())};
}

const frontend::SourceFile &EmitterContext::fileOf(const SyntaxNode &node) const {
    if (compilerMutation() == 69) // mutation 69: a panic names the entry file
        return *program.modules[0]->file;
    return *files_.at(node.span.file).file;
}

void EmitterContext::locate(const SyntaxNode &node) {
    uint32_t id = compilerMutation() == 69 ? program.modules[0]->file->id() : node.span.file;
    const FileEntry &entry = files_.at(id); // mutation 69: every location names the entry file
    fileId = entry.hirFile;
    frontend::LineColumn at = entry.file->lineColumn(node.span.begin);
    builder.setCurrentLocation(
        {fileId, static_cast<unsigned>(at.line), static_cast<unsigned>(at.column)});
}

} // namespace saqut::compiler::emit
