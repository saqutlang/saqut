// `as` conversions (DECISIONS.md L-3, K-58). CastRules.cpp decides what a conversion does; this
// class lowers each action with existing HIR instructions only. `conv` panics when the value does
// not fit, so every `conv` here is applied to a value proven to fit: an `as` never panics.
#pragma once

#include "compiler/CastRules.h"
#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ExpressionEmitter;
class StringEmitter;
class TypeEmitter;

class CastEmitter {
  public:
    CastEmitter(EmitterContext &context, ExpressionEmitter &expressions, StringEmitter &strings,
                TypeEmitter &types)
        : context_(context), builder_(context.builder), expressions_(expressions),
          strings_(strings), types_(types) {}
    Val emitCast(const frontend::SyntaxNode &node);

  private:
    hir::Value *wrapInteger(Ty from, Ty to, hir::Value *value);
    hir::Value *clampInteger(Ty from, Ty to, hir::Value *value);
    hir::Value *roundDecimal(CastAction mode, Ty to, hir::Value *value);
    hir::Value *roundDouble(CastAction mode, Ty to, hir::Value *value);
    hir::Value *saturateToInteger(hir::Value *original, hir::Value *rounded, Ty to);

    EmitterContext &context_;
    hir::Builder &builder_;
    ExpressionEmitter &expressions_;
    StringEmitter &strings_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
