// Counted loops split into chunks (DECISIONS.md K-115): `for (let i = a; i < bound; i += 1)` whose
// bound cannot change inside the loop runs at most kPreemptChunkIterations iterations between two
// preemption polls. The inner loop has no poll, so LLVM can still vectorize it.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ExpressionEmitter;
class FlowEmitter;
class ScopeEmitter;
class StatementEmitter;
class TypeEmitter;

class CountedLoopEmitter {
  public:
    CountedLoopEmitter(EmitterContext &context, ExpressionEmitter &expressions, FlowEmitter &flow,
                       ScopeEmitter &scopes, StatementEmitter &statements, TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state),
          expressions_(expressions), flow_(flow), scopes_(scopes), statements_(statements),
          types_(types) {}
    const frontend::SyntaxNode *countedBound(const frontend::SyntaxNode &node);
    void emitCountedFor(const frontend::SyntaxNode &node, const frontend::SyntaxNode &bound);
    const frontend::SyntaxNode *countedWhileBound(const frontend::SyntaxNode &node);
    void emitCountedLoop(const frontend::SyntaxNode *init, const frontend::SyntaxNode &condition,
                         const frontend::SyntaxNode &step, const frontend::SyntaxNode &body,
                         bool stepIsLast, const frontend::SyntaxNode &bound);

  private:
    Val widen(Val value);

    void emitChunkStart(const frontend::SyntaxNode &condition,
                        const frontend::SyntaxNode &boundNode, hir::Var *limit);
    void emitRoundBody(const frontend::SyntaxNode &body, bool stepIsLast);
    void emitChunkDone(const frontend::SyntaxNode &condition, const frontend::SyntaxNode &boundNode,
                       hir::Block *pollBlock, hir::Block *start, hir::Block *endBlock);

    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
