// CountedLoopEmitter: see CountedLoopEmitter.h.
#include "compiler/emit/CountedLoopEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// A 32-bit or 64-bit integer value as i64 (sign extension), so `index + chunk` cannot overflow.
Val CountedLoopEmitter::widen(Val value) {
    if (value.type == Ty::Long)
        return value;
    hir::Type *longT = types_.hirType(Ty::Long);
    return {builder_.conv(types_.hirType(value.type), value.value, longT), Own::Plain, Ty::Long};
}

bool CountedLoopEmitter::emitFor(const SyntaxNode &node) {
    std::optional<CountedShape> shape = shapes_.ofFor(node);
    if (!shape)
        return false;
    emitLoop(node.children[0],
             {node.children[1], node.children[2], node.children[3], false, *shape});
    return true;
}

bool CountedLoopEmitter::emitWhile(const SyntaxNode &node) {
    std::optional<CountedShape> shape = shapes_.ofWhile(node);
    if (!shape)
        return false;
    const SyntaxNode *body = node.children[1];
    emitLoop(nullptr, {node.children[0], body->children.back(), body, true, *shape});
    return true;
}

void CountedLoopEmitter::emitLoop(const SyntaxNode *init, const Loop &loop) {
    scopes_.pushScope();
    if (init != nullptr)
        statements_.emitStatement(*init);
    hir::Block *endBlock = builder_.declareBlock(context_.uniqueName("for.end"));
    if (loop.shape.needsRoom()) {
        hir::Block *split = builder_.declareBlock(context_.uniqueName("for.split"));
        hir::Block *written = builder_.declareBlock(context_.uniqueName("for.written"));
        builder_.condBr(hasRoom(loop), split, written);
        flow_.startBlock(written);
        emitAsWritten(loop, endBlock);
        flow_.startBlock(split);
    }
    emitChunks(loop, endBlock);
    flow_.startBlock(endBlock);
    scopes_.popScope();
}

// The counter cannot wrap before the condition fails: the last value that passes it can take one
// more step.
hir::Value *CountedLoopEmitter::hasRoom(const Loop &loop) {
    hir::Type *longT = types_.hirType(Ty::Long);
    Val bound = widen(expressions_.emitExpression(*loop.shape.bound));
    Ty counter = context_.typeOf(*loop.condition->children[0]);
    int64_t step = loop.shape.step;
    int64_t slack = loop.shape.inclusive ? 0 : 1;
    if (compilerMutation() == 729) // mutation 729: the counter is taken to never wrap
        return builder_.constBool(true);
    if (step > 0) {
        int64_t largest = counter == Ty::Long ? INT64_MAX : INT32_MAX;
        return builder_.compare(hir::Op::Le, longT, bound.value,
                                builder_.constSigned(longT, largest - step + slack));
    }
    int64_t smallest = counter == Ty::Long ? INT64_MIN : INT32_MIN;
    return builder_.compare(hir::Op::Ge, longT, bound.value,
                            builder_.constSigned(longT, smallest - step - slack));
}

// The first value of the counter the condition rejects, going the way of the loop.
Val CountedLoopEmitter::exclusiveBound(const Loop &loop) {
    Val bound = widen(expressions_.emitExpression(*loop.shape.bound));
    bool lastStepLost = loop.shape.step > 0
                            ? compilerMutation() == 728  // mutation 728: `<=` as `<`
                            : compilerMutation() == 731; // mutation 731: `>=` as `>`
    if (!loop.shape.inclusive || lastStepLost)
        return bound;
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Value *past = builder_.constSigned(longT, loop.shape.step > 0 ? 1 : -1);
    return {builder_.addWrap(longT, bound.value, past), Own::Plain, Ty::Long};
}

void CountedLoopEmitter::emitChunks(const Loop &loop, hir::Block *endBlock) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Block *start = builder_.declareBlock(context_.uniqueName("for.chunk"));
    hir::Block *condBlock = builder_.declareBlock(context_.uniqueName("for.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(context_.uniqueName("for.body"));
    hir::Block *stepBlock = builder_.declareBlock(context_.uniqueName("for.step"));
    hir::Block *doneBlock = builder_.declareBlock(context_.uniqueName("for.chunk.done"));
    hir::Block *pollBlock = builder_.declareBlock(context_.uniqueName("for.poll"));
    hir::Var *limit = builder_.declareVariable(longT, context_.uniqueName("chunk.limit"),
                                               builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(limit);
    builder_.br(start);
    flow_.startBlock(start);
    emitChunkStart(loop, limit);
    builder_.br(condBlock);
    flow_.startBlock(condBlock);
    Val current = widen(expressions_.emitExpression(*loop.condition->children[0]));
    hir::Op goesOn = loop.shape.step > 0 ? hir::Op::Lt : hir::Op::Gt;
    builder_.condBr(builder_.compare(goesOn, longT, current.value, limit), bodyBlock, doneBlock);
    flow_.startBlock(bodyBlock);
    state_.loops.push_back({endBlock, stepBlock, state_.scopes.size()});
    emitRoundBody(*loop.body, loop.stepIsLast);
    if (!state_.terminated)
        builder_.br(stepBlock);
    state_.loops.pop_back();
    flow_.startBlock(stepBlock);
    statements_.emitStatement(*loop.step);
    builder_.br(condBlock);
    flow_.startBlock(doneBlock);
    emitChunkDone(loop, pollBlock, start, endBlock);
}

// The loop with a poll at every step, for a bound that leaves the counter no room.
void CountedLoopEmitter::emitAsWritten(const Loop &loop, hir::Block *endBlock) {
    hir::Block *condBlock = builder_.declareBlock(context_.uniqueName("for.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(context_.uniqueName("for.body"));
    hir::Block *stepBlock = builder_.declareBlock(context_.uniqueName("for.step"));
    builder_.br(condBlock);
    flow_.startBlock(condBlock);
    Val condition = expressions_.emitExpression(*loop.condition);
    builder_.condBr(condition.value, bodyBlock, endBlock);
    flow_.startBlock(bodyBlock);
    state_.loops.push_back({endBlock, stepBlock, state_.scopes.size()});
    emitRoundBody(*loop.body, loop.stepIsLast);
    if (!state_.terminated)
        builder_.br(stepBlock);
    state_.loops.pop_back();
    flow_.startBlock(stepBlock);
    statements_.emitStatement(*loop.step);
    flow_.emitSafepoint();
    builder_.br(condBlock);
}

// The end of the chunk that starts at the current index.
void CountedLoopEmitter::emitChunkStart(const Loop &loop, hir::Var *limit) {
    hir::Type *longT = types_.hirType(Ty::Long);
    Val index = widen(expressions_.emitExpression(*loop.condition->children[0]));
    Val bound = exclusiveBound(loop);
    int64_t size = rt::config::kPreemptChunkIterations * loop.shape.step;
    hir::Op before = loop.shape.step > 0 ? hir::Op::Lt : hir::Op::Gt;
    // a `long` index near its maximum: the end of the chunk wraps behind the index; then the chunk
    // ends at the bound
    hir::Value *wanted = builder_.addWrap(longT, index.value, builder_.constSigned(longT, size));
    hir::Value *fits = builder_.compare(before, longT, wanted, bound.value);
    hir::Var *end = builder_.declareVariable(longT, context_.uniqueName("chunk.end"),
                                             builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(end);
    builder_.assignTo(builder_.select(longT, fits, wanted, bound.value), end);
    hir::Value *whole = compilerMutation() == 243 // mutation 243: a wrapped chunk end is used
                            ? builder_.constBool(false)
                            : builder_.compare(before, longT, wanted, index.value);
    builder_.assignTo(builder_.select(longT, whole, bound.value, end), limit);
}

void CountedLoopEmitter::emitRoundBody(const SyntaxNode &body, bool stepIsLast) {
    if (stepIsLast) {
        scopes_.pushScope();
        for (size_t k = 0; k + 1 < body.children.size(); ++k)
            statements_.emitStatement(*body.children[k]);
        scopes_.popScope();
    } else {
        statements_.emitBlock(body, true);
    }
}

// The chunk is used up: poll and start the next one, or leave the loop.
void CountedLoopEmitter::emitChunkDone(const Loop &loop, hir::Block *pollBlock, hir::Block *start,
                                       hir::Block *endBlock) {
    hir::Type *longT = types_.hirType(Ty::Long);
    Val after = widen(expressions_.emitExpression(*loop.condition->children[0]));
    Val again = exclusiveBound(loop);
    if (compilerMutation() == 183) // mutation 183: the last iteration of a split loop is dropped
        after = {builder_.add(longT, after.value, builder_.constSigned(longT, 1)), Own::Plain,
                 Ty::Long};
    hir::Op before = loop.shape.step > 0 ? hir::Op::Lt : hir::Op::Gt;
    builder_.condBr(builder_.compare(before, longT, after.value, again.value), pollBlock, endBlock);
    flow_.startBlock(pollBlock);
    if (compilerMutation() !=
        184) // mutation 184: the outer loop of a split counted loop never polls
        builder_.safepoint();
    builder_.br(start);
}

} // namespace saqut::compiler::emit
