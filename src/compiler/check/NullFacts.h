// What the checker knows about opt locals being non-null (DECISIONS.md K-194): the facts a
// condition gives and the names a piece of code assigns. The state itself lives in the Symbols.
#pragma once

#include "compiler/check/BodyState.h"
#include "frontend/SyntaxTree.h"

#include <string_view>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

// The opt locals that hold a value when a condition is true, and when it is false.
struct NullFacts {
    std::vector<Symbol *> whenTrue;
    std::vector<Symbol *> whenFalse;
};

// The names assigned below a node (by name: a shadowing declaration only makes this stricter).
struct AssignedNames {
    std::unordered_set<std::string_view> anywhere;
    // by `=` or `out`: a compound assignment (`x += 1`) leaves a value there
    std::unordered_set<std::string_view> emptying;
    std::unordered_set<std::string_view> inLambda;
};

AssignedNames assignedNames(const frontend::SyntaxNode &node);

} // namespace saqut::compiler
