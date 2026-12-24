// Counted loops split into chunks (DECISIONS.md K-115): a loop of one of the shapes of
// CountedLoopShape.h runs at most kPreemptChunkIterations iterations between two preemption polls.
// The inner loop has no poll, so LLVM can still vectorize it.
#pragma once

#include "compiler/emit/CountedLoopShape.h"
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
          types_(types), shapes_(context, scopes) {}
    // False when the loop has no such shape: nothing is emitted then.
    bool emitFor(const frontend::SyntaxNode &node);
    bool emitWhile(const frontend::SyntaxNode &node);

  private:
    struct Loop {
        const frontend::SyntaxNode *condition = nullptr;
        const frontend::SyntaxNode *step = nullptr;
        const frontend::SyntaxNode *body = nullptr;
        bool stepIsLast = false; // `while`: the step is the body's last statement
        CountedShape shape;
    };
    Val widen(Val value);
    Val exclusiveBound(const Loop &loop);
    hir::Value *hasRoom(const Loop &loop);
    void emitChunks(const Loop &loop, hir::Block *endBlock);
    void emitChunkStart(const Loop &loop, hir::Var *limit);
    void emitAsWritten(const Loop &loop, hir::Block *endBlock);
    void emitRoundBody(const frontend::SyntaxNode &body, bool stepIsLast);
    void emitChunkDone(const Loop &loop, hir::Block *pollBlock, hir::Block *start,
                       hir::Block *endBlock);
    void emitLoop(const frontend::SyntaxNode *init, const Loop &loop);

    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TypeEmitter &types_;
    CountedLoopShapes shapes_;
};

} // namespace saqut::compiler::emit
