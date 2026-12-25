// What the words of an `extern` block name on the C side, shared by the declarations of its
// functions (ExternDeclarations.cpp) and of its structs (ExternStructs.cpp).
#pragma once

#include "compiler/ProgramInfo.h"

#include <optional>
#include <string_view>

namespace saqut::compiler::externs {

struct CType {
    rt::ForeignKind kind;
    Ty type; // what saQut code sees
    int32_t handle = 0;
};

// A number or bool, by its saQut or C name.
std::optional<CType> scalarType(std::string_view name);
// The type is exactly the name `word`.
bool isWord(const frontend::SyntaxNode &type, std::string_view word);
// `opt<string>`
bool isOptionalString(const frontend::SyntaxNode &type);

} // namespace saqut::compiler::externs
