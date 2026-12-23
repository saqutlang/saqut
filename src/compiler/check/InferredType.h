// Which initializers show their type on the line, so that `let`/`const` may leave the type out
// (DECISIONS.md L-1.1). The answers are purely syntactic.
#pragma once

#include "compiler/Types.h"
#include "frontend/SyntaxTree.h"

namespace saqut::compiler {

// bool, int, double or string for a literal (a number may have one `-`); Ty::Error otherwise.
// Whether an integer literal fits int is asked separately.
Ty literalTypeOf(const frontend::SyntaxNode &initializer);

// `new T(...)` as written with the `new` keyword (`channel<T>(n)` is not one).
bool isPlainNew(const frontend::SyntaxNode &initializer);

// A declarator written without `: type` that has an initializer.
bool isUntypedDeclarator(const frontend::SyntaxNode &declarator);

// What a declarator without a written type got.
struct InferredType {
    Ty type = Ty::Error;
    bool checked = false; // the initializer is already type checked (or reported)
};

} // namespace saqut::compiler
