// HeavyIR -> LightIR: what every part of the lowering shares. A class takes from the context only
// the references it needs.
#pragma once

#include "heavyir/HIR.h"
#include "heavyir/Lower.h"
#include "lightir/Builder.h"
#include "lightir/IR.h"
#include "support/CompilerMutation.h"
#include <string>
#include <unordered_map>

namespace saqut::hir::lowering {

namespace L = saqut::lir;

struct LowerContext {
    const Module &source;
    const LowerOptions &options;
    L::Module &out;
    L::Builder &builder;
    L::TypeContext &types;
};

// The LightIR function of every HeavyIR function
using FunctionMap = std::unordered_map<const Function *, L::Function *>;

// `+`, `-`, `*` and unary `-` are checked only under `--debug` (K-80).
inline bool checksOverflow(const LowerOptions &options) {
    if (compilerMutation() == 241) // mutation 241: a release build checks too
        return true;
    return options.debug && compilerMutation() != 242; // mutation 242: `--debug` does not check
}

// The symbol-name form of a type's text
std::string mangle(const Type *type);

} // namespace saqut::hir::lowering
