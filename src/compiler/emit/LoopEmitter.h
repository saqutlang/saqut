// `if`, `while` and `for`.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountedLoopEmitter;
class ExpressionEmitter;
class FlowEmitter;
class ScopeEmitter;
class StatementEmitter;

class LoopEmitter {
  public:
    LoopEmitter(EmitterContext &context, CountedLoopEmitter &countedLoops,
                ExpressionEmitter &expressions, FlowEmitter &flow, ScopeEmitter &scopes,
                StatementEmitter &statements)
        : context_(context), builder_(context.builder), state_(context.state),
          countedLoops_(countedLoops), expressions_(expressions), flow_(flow), scopes_(scopes),
          statements_(statements) {}
    void emitIf(const frontend::SyntaxNode &node);
    void emitWhile(const frontend::SyntaxNode &node);
    void emitFor(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    CountedLoopEmitter &countedLoops_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
};

} // namespace saqut::compiler::emit
