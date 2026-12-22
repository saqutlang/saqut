// LoopEmitter: see LoopEmitter.h.
#include "compiler/emit/LoopEmitter.h"
#include "compiler/emit/CountedLoopEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

void LoopEmitter::emitIf(const SyntaxNode &node) {
    Val condition = expressions_.emitExpression(*node.children[0]);
    bool hasElse = node.children.size() > 2;
    LazyBlock end{context_.uniqueName("if.end"), nullptr};
    hir::Block *thenBlock = builder_.declareBlock(context_.uniqueName("then"));
    hir::Block *elseBlock =
        hasElse ? builder_.declareBlock(context_.uniqueName("else")) : flow_.useLazy(end);
    builder_.condBr(condition.value, thenBlock, elseBlock);
    flow_.startBlock(thenBlock);
    statements_.emitBlock(*node.children[1], true);
    if (!state_.terminated)
        builder_.br(flow_.useLazy(end));
    if (hasElse) {
        flow_.startBlock(elseBlock);
        const SyntaxNode &otherwise = *node.children[2];
        if (otherwise.kind == NodeKind::Block)
            statements_.emitBlock(otherwise, true);
        else
            emitIf(otherwise);
        if (!state_.terminated)
            builder_.br(flow_.useLazy(end));
    }
    if (end.block != nullptr)
        flow_.startBlock(end.block);
    else
        state_.terminated = true; // both branches left the function or the loop
}

void LoopEmitter::emitWhile(const SyntaxNode &node) {
    FlowEmitter::PollScope pollScope(flow_, *node.children[1]);
    if (const SyntaxNode *bound = countedLoops_.countedWhileBound(node)) {
        countedLoops_.emitCountedLoop(nullptr, *node.children[0],
                                      *node.children[1]->children.back(), *node.children[1], true,
                                      *bound);
        return;
    }
    hir::Block *condBlock = builder_.declareBlock(context_.uniqueName("while.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(context_.uniqueName("while.body"));
    hir::Block *endBlock = builder_.declareBlock(context_.uniqueName("while.end"));
    builder_.br(condBlock);
    flow_.startBlock(condBlock);
    Val condition = expressions_.emitExpression(*node.children[0]);
    builder_.condBr(condition.value, bodyBlock, endBlock);
    flow_.startBlock(bodyBlock);
    state_.loops.push_back({endBlock, condBlock, state_.scopes.size(), true});
    statements_.emitBlock(*node.children[1], true);
    if (!state_.terminated) {
        flow_.emitSafepoint();
        builder_.br(condBlock);
    }
    state_.loops.pop_back();
    flow_.startBlock(endBlock);
}

// for (init; condition; step) { body }: `continue` jumps to the step block. The initializer's
// variables belong to a scope that ends after the loop, so they survive every iteration.
void LoopEmitter::emitFor(const SyntaxNode &node) {
    FlowEmitter::PollScope pollScope(flow_, *node.children[3]);
    if (const SyntaxNode *bound = countedLoops_.countedBound(node)) {
        countedLoops_.emitCountedFor(node, *bound);
        return;
    }
    scopes_.pushScope();
    if (node.children[0]->kind != NodeKind::Missing)
        statements_.emitStatement(*node.children[0]);
    hir::Block *condBlock = builder_.declareBlock(context_.uniqueName("for.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(context_.uniqueName("for.body"));
    hir::Block *stepBlock = builder_.declareBlock(context_.uniqueName("for.step"));
    hir::Block *endBlock = builder_.declareBlock(context_.uniqueName("for.end"));
    builder_.br(condBlock);
    flow_.startBlock(condBlock);
    if (node.children[1]->kind == NodeKind::Missing) {
        builder_.br(bodyBlock);
    } else {
        Val condition = expressions_.emitExpression(*node.children[1]);
        builder_.condBr(condition.value, bodyBlock, endBlock);
    }
    flow_.startBlock(bodyBlock);
    state_.loops.push_back({endBlock, stepBlock, state_.scopes.size()});
    statements_.emitBlock(*node.children[3], true);
    if (!state_.terminated)
        builder_.br(stepBlock);
    state_.loops.pop_back();
    flow_.startBlock(stepBlock);
    if (node.children[2]->kind != NodeKind::Missing)
        statements_.emitStatement(*node.children[2]);
    flow_.emitSafepoint();
    builder_.br(condBlock);
    flow_.startBlock(endBlock);
    scopes_.popScope();
}

} // namespace saqut::compiler::emit
