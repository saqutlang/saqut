// Result<T> (DECISIONS.md L-8.5-8.7). A Result is a value struct {value : opt<T>, error :
// opt<Error>}: it failed when `error` holds a value. Both fields are opt, so the struct's zero is
// a valid (empty) Result and RC releases whatever it holds. Also `weak(x)`.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ErrorEmitter;
class ExpressionEmitter;
class FlowEmitter;
class LocalEmitter;
class OptionalEmitter;
class ScopeEmitter;
class StatementEmitter;
class TypeEmitter;

class ResultEmitter {
  public:
    ResultEmitter(EmitterContext &context, ConversionEmitter &conversions,
                  CountingEmitter &counting, ErrorEmitter &errors, ExpressionEmitter &expressions,
                  FlowEmitter &flow,
                  LocalEmitter &locals, OptionalEmitter &optionals, ScopeEmitter &scopes,
                  StatementEmitter &statements, TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state),
          conversions_(conversions), counting_(counting), errors_(errors),
          expressions_(expressions), flow_(flow),
          locals_(locals), optionals_(optionals), scopes_(scopes), statements_(statements),
          types_(types) {}
    Val emitErrorCall(const frontend::SyntaxNode &node);
    Val emitWeakCall(const frontend::SyntaxNode &node);
    Val emitWeakGet(const frontend::SyntaxNode &node);
    Val emitPropagate(const frontend::SyntaxNode &node);
    Val emitResultChoice(const frontend::SyntaxNode &node, bool isCatch);

  private:
    hir::Value *resultFailed(Ty resultType, hir::Value *result);
    hir::Value *resultValue(Ty resultType, hir::Value *result);
    hir::Value *resultError(Ty resultType, hir::Value *result);
    Val takeResultValue(const Val &left);

    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ErrorEmitter &errors_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    LocalEmitter &locals_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
