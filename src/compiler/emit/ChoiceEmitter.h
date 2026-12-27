// opt values and control flow used as a value (DECISIONS.md L-6, L-8). A value `if` / `else` block
// / `??` writes its result into a hidden slot: every path stores an owned value and jumps to the
// end, where the slot is read once as an owned temporary. A loop expression pushes every `yield`
// into a new array instead.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class ForEachEmitter;
class LocalEmitter;
class LoopEmitter;
class OptionalEmitter;
class ScopeEmitter;
class StatementEmitter;
class TypeEmitter;

class ChoiceEmitter {
  public:
    ChoiceEmitter(EmitterContext &context, ConversionEmitter &conversions,
                  CountingEmitter &counting, ExpressionEmitter &expressions, FlowEmitter &flow,
                  ForEachEmitter &forEach, LocalEmitter &locals, LoopEmitter &loops,
                  OptionalEmitter &optionals, ScopeEmitter &scopes, StatementEmitter &statements,
                  TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state),
          conversions_(conversions), counting_(counting), expressions_(expressions), flow_(flow),
          forEach_(forEach), locals_(locals), loops_(loops), optionals_(optionals), scopes_(scopes),
          statements_(statements), types_(types) {}
    Val emitNull(const frontend::SyntaxNode &node);
    // A read the checker proved non-null (DECISIONS.md K-194): the value of the opt, no check.
    Val unwrapNarrowed(Val optional, Ty optionalType);
    Val emitNullComparison(const frontend::SyntaxNode &node);
    Val emitOptionalChoice(const frontend::SyntaxNode &node, bool isElseBlock);
    Val emitIfExpression(const frontend::SyntaxNode &node);
    Val emitLoopExpression(const frontend::SyntaxNode &node);
    void emitYield(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    ForEachEmitter &forEach_;
    LocalEmitter &locals_;
    LoopEmitter &loops_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
