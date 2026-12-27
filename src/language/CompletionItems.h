// The list being built: one entry per name, hidden `__` names never enter.
#pragma once

#include "compiler/ProgramInfo.h"
#include "language/Completion.h"
#include "language/Index.h"
#include "language/Signature.h"

#include <unordered_set>

namespace saqut::language {

class CompletionItems {
  public:
    explicit CompletionItems(const compiler::CheckedProgram &checked) : writer_(checked) {}
    void plain(std::string name, std::string detail, SymbolKind kind, std::string summary = {});
    // `node` null: a built-in one without a declaration
    void declared(const std::string &name, const frontend::SyntaxNode *node, SymbolKind kind);
    std::vector<Completion> take() { return std::move(items_); }

  private:
    SignatureWriter writer_;
    std::unordered_set<std::string> seen_;
    std::vector<Completion> items_;
};

// CompletionMembers.cpp
// Whether `new name(...)` is allowed in the body of class `from` (null: outside every class).
bool canConstruct(const compiler::ModuleScope &module, const std::string &name,
                  const compiler::StructInfo *from);

void valueMembers(CompletionItems &items, const compiler::CheckedProgram &checked,
                  const compiler::Probe &probe);
void staticMembers(CompletionItems &items, const compiler::Probe &probe);
void typeMembers(CompletionItems &items, const compiler::CheckedProgram &checked,
                 compiler::Ty type);
void fieldNames(CompletionItems &items, compiler::Ty type);

} // namespace saqut::language
