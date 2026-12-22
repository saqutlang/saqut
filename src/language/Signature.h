// A declaration written as saQut source, and the comment above it (hover, outline, completion).
#pragma once

#include "compiler/Compiler.h"
#include "compiler/Types.h"

#include <string>
#include <unordered_map>

namespace saqut::language {

class SignatureWriter {
  public:
    explicit SignatureWriter(const compiler::CheckedProgram &checked);
    // `int area(shape : Shape)`, `let total : int`, `Point.x : int`
    std::string signature(const frontend::SyntaxNode &declaration) const;
    // The `//` lines directly above the declaration, without the slashes.
    std::string documentation(const frontend::SyntaxNode &declaration) const;
    // The type a variable, parameter or field declaration has; Ty::Error when unknown.
    compiler::Ty typeOf(const frontend::SyntaxNode &declaration) const;

  private:
    struct Context {
        const frontend::SyntaxNode *parent = nullptr;  // the declaration it is written in
        const frontend::SyntaxNode *keyword = nullptr; // Let / Const of a declarator
    };
    void collect(const frontend::SyntaxNode &node, const Context &context);
    std::string slice(const frontend::SyntaxNode &node, size_t end) const;
    std::string variable(const frontend::SyntaxNode &declaration) const;
    std::string member(const frontend::SyntaxNode &declaration) const;

    const compiler::CheckedProgram &checked_;
    std::unordered_map<const frontend::SyntaxNode *, Context> contexts_;
};

} // namespace saqut::language
