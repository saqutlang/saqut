// How a language opt<T> is represented (DECISIONS.md L-8.1, K-4). HIR's own `opt` wraps only
// references (string, array, obj); an opt of anything else (opt<int>, opt<opt<string>>) becomes a
// value struct {has : bool, value : T} whose zero is "no value". Only this class knows the
// difference.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class TypeEmitter;

class OptionalEmitter {
  public:
    OptionalEmitter(EmitterContext &context, TypeEmitter &types)
        : context_(context), builder_(context.builder), types_(types) {}
    hir::TypeDef *optionalStruct(Ty optionalType);
    hir::Value *optionalNone(Ty optionalType);
    hir::Value *optionalWrap(Ty optionalType, hir::Value *value);
    hir::Value *optionalHas(Ty optionalType, hir::Value *value);
    hir::Value *optionalGet(Ty optionalType, hir::Value *value);

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    TypeEmitter &types_;
    std::unordered_map<Ty, hir::TypeDef *> optionalStructs_; // opt<T> of a non-reference T
};

} // namespace saqut::compiler::emit
