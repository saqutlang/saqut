// The members of a type as hover text: signatures only, never a body or a default value.
#pragma once

#include "compiler/Compiler.h"
#include "language/Signature.h"

#include <string>
#include <vector>

namespace saqut::language {

struct OutlineOptions {
    bool outside = false; // private members are left out
    size_t limit = 0;     // member lines of a struct, class or interface; 0: all of them
};

// `header { ... }` with one member on each line; `header {}` without any.
std::string outline(const std::string &header, const std::vector<std::string> &members);

// Empty for a declaration that is not a type with members.
std::string typeOutline(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                        const frontend::SyntaxNode &declaration,
                        const OutlineOptions &options = {});

} // namespace saqut::language
