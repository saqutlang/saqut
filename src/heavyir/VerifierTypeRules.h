// Internal to the HeavyIR verifier: which types are well formed and which constants fit their type.
#pragma once

#include "heavyir/HIR.h"

#include <string>

namespace saqut::hir::verification {

// stackref/bound values point into a frame: they may never outlive it (docs/heavyir-lowering.md
// "Stack references")
inline constexpr const char *kStackBoundRule =
    "a stack-bound value (stackref, bound, or a struct holding one) lives only in "
    "%temporaries, parameters, arguments and struct values";

// is the type well formed (opt only around a reference, void only as a return type...); false:
// `why` says what is wrong
bool isWellFormed(const Type *type, std::string &why);

// type rules of constants; false: `why` says what is wrong
bool isConstantWellTyped(const Value *value, std::string &why);

} // namespace saqut::hir::verification
