// Blocks, panics of the frontend's own checks and the preemption polls of loops (K-103, K-115).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ScopeEmitter;
class TypeEmitter;

class FlowEmitter {
  public:
    FlowEmitter(EmitterContext &context, ScopeEmitter &scopes, TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state), scopes_(scopes),
          types_(types) {}
    // K-115 loop splitting: `limit` is the end of the current chunk; `start` computes it, `done`
    // polls.
    struct Chunks {
        hir::Var *limit = nullptr;
        hir::Block *start = nullptr, *done = nullptr;
        bool active = false;
    };
    // Suppresses the loop polls inside `body` while it is alive, where K-115 allows it.
    struct PollScope {
        FlowEmitter &emitter;
        bool saved;
        PollScope(FlowEmitter &owner, const frontend::SyntaxNode &body);
        ~PollScope() { emitter.state_.pollSuppressed = saved; }
    };
    void startBlock(hir::Block *block);
    // Creates the block on first use (an unreferenced declared block would stay empty and fail
    // verification)
    hir::Block *useLazy(LazyBlock &lazy);
    void finishValueForm(LazyBlock &end);
    hir::Value *toIndex(hir::Value *intValue);
    hir::Value *toInt(hir::Value *longValue);
    Chunks beginChunks(hir::Var *index, hir::Var *length, hir::Block *end);
    hir::Value *chunkBound(const Chunks &chunks,
                           hir::Var *length); // the value the inner condition compares with
    void finishChunks(const Chunks &chunks, hir::Var *index, hir::Var *length, hir::Block *end);
    // the preemption poll (K-103); nothing under --preempt=off
    void emitSafepoint();

  private:
    // K-115 addition: a loop in a std function whose body calls no user function value gets no loop
    // poll.
    bool callsFunctionValue(const frontend::SyntaxNode &node);

    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
