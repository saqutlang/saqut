// The name index of a checked program: every written name with the declaration it means
// (DECISIONS.md K-136). Built from the syntax trees and the checker's tables when a query asks.
#pragma once

#include "compiler/Compiler.h"
#include "compiler/ProgramInfo.h"
#include "compiler/TypeTable.h"

#include <string>
#include <vector>

namespace saqut::language {

// One name in the source.
struct Occurrence {
    frontend::SourceSpan name;
    // the node that declares the entity; null for a built-in one (`print`, `a.length`)
    const frontend::SyntaxNode *declaration = nullptr;
    const frontend::SyntaxNode *node = nullptr; // the node that writes the name
    // where "go to definition" jumps when it is not `declaration` (`new C` -> the constructor)
    const frontend::SyntaxNode *definition = nullptr;
    const frontend::SyntaxNode *call = nullptr; // the call this name is the callee of
    bool isDeclaration = false;
};

// Lets a query name and build types (tyName, substitute) on top of the checker's table.
class QueryTypes {
  public:
    explicit QueryTypes(const compiler::CheckedProgram &checked)
        : table_(&checked.types()), use_(table_) {}

  private:
    compiler::TypeTable table_;
    compiler::TypeTable::Use use_;
};

std::vector<Occurrence> buildIndex(const compiler::CheckedProgram &checked);

// The span of a node's name (`text`, a view into the file); false when it has none.
bool nameSpanOf(const compiler::CheckedProgram &checked, const frontend::SyntaxNode &node,
                frontend::SourceSpan &span);
// Names starting with `__` are hidden primitives and std internals: no query shows them.
bool isHiddenName(std::string_view name);
// A method of a class or interface, its own or an inherited one.
const compiler::MethodInfo *findClassMethod(const compiler::StructInfo *type,
                                            std::string_view name);
// The occurrence at `offset` of file `file`, also when the cursor is right behind the name.
const Occurrence *occurrenceAt(const std::vector<Occurrence> &index, uint32_t file, size_t offset);

} // namespace saqut::language
