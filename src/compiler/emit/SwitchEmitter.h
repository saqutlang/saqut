// Enums and switch (DECISIONS.md L-6.4, 6.6, 7.8). An enum is an i32. A switch evaluates its
// subject once (kept in a hidden local of a scope around the switch, so a string subject is
// released on every way out) and tests the cases in order; there is no fallthrough.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ErrorEmitter;
class ExpressionEmitter;
class FlowEmitter;
class LocalEmitter;
class ScopeEmitter;
class StatementEmitter;
class TypeEmitter;

class SwitchEmitter {
  public:
    SwitchEmitter(EmitterContext &context, ConversionEmitter &conversions,
                  CountingEmitter &counting, ErrorEmitter &errors, ExpressionEmitter &expressions,
                  FlowEmitter &flow,
                  LocalEmitter &locals, ScopeEmitter &scopes, StatementEmitter &statements,
                  TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), conversions_(conversions), counting_(counting), errors_(errors),
          expressions_(expressions), flow_(flow), locals_(locals), scopes_(scopes),
          statements_(statements), types_(types) {}
    Val emitEnumValue(const frontend::SyntaxNode &node);
    Val emitEnumFrom(const frontend::SyntaxNode &node);
    void emitSwitchStatement(const frontend::SyntaxNode &node);
    Val emitSwitchExpression(const frontend::SyntaxNode &node);

  private:
    hir::Value *caseMatches(const Val &subject, const frontend::SyntaxNode &value);
    void emitSwitchCases(const frontend::SyntaxNode &node, hir::Var *slot, Ty type, LazyBlock &end);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ErrorEmitter &errors_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    LocalEmitter &locals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
