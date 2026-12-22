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

namespace {

// True when `name` is the target of an assignment anywhere below `node` (lambda bodies included).
bool assignsName(const SyntaxNode &node, std::string_view name) {
    if (node.kind == NodeKind::Assignment && !node.children.empty() &&
        node.children[0]->kind == NodeKind::Name && node.children[0]->text == name)
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && assignsName(*child, name))
            return true;
    return false;
}

// True when a lambda anywhere below `node` assigns `name` (a callee could then change a bound
// unseen).
bool lambdaAssigns(const SyntaxNode &node, std::string_view name) {
    if (node.kind == NodeKind::Lambda)
        return assignsName(node, name);
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && lambdaAssigns(*child, name))
            return true;
    return false;
}

bool hasContinue(const SyntaxNode &node) {
    if (node.kind == NodeKind::Continue)
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && hasContinue(*child))
            return true;
    return false;
}

bool isIntegerLiteral(const SyntaxNode &node, std::string_view text) {
    return node.kind == NodeKind::Integer && node.text == text;
}

// `i += 1` or `i = i + 1` for the variable `name`.
bool stepsByOne(const SyntaxNode &step, std::string_view name) {
    if (step.kind != NodeKind::Assignment || step.children.size() != 2)
        return false;
    const SyntaxNode &target = *step.children[0];
    const SyntaxNode &value = *step.children[1];
    if (target.kind != NodeKind::Name || target.text != name)
        return false;
    if (step.text == "+=")
        return isIntegerLiteral(value, "1");
    if (step.text != "=" || value.kind != NodeKind::Binary || value.text != "+")
        return false;
    return value.children[0]->kind == NodeKind::Name && value.children[0]->text == name &&
           isIntegerLiteral(*value.children[1], "1");
}

} // namespace

// The bound expression of a splittable loop, or null. Needs: a single `let i : int|long = ...`
// initializer, the condition `i < bound`, the step `i += 1`, a body that never assigns `i`, and a
// bound that is a literal or a local name nothing in the loop (or in a lambda of the function)
// assigns.
const SyntaxNode *CountedLoopEmitter::countedBound(const SyntaxNode &node) {
    if (rt::preemptDisabled() || state_.pollSuppressed || compilerMutation() == 182)
        return nullptr; // mutation 182: no loop is split
    const SyntaxNode &init = *node.children[0];
    const SyntaxNode &condition = *node.children[1];
    const SyntaxNode &step = *node.children[2];
    if (init.kind != NodeKind::Let || init.children.size() != 1)
        return nullptr;
    const SyntaxNode &declarator = *init.children[0];
    if (declarator.children.size() < 2)
        return nullptr;
    Ty type = context_.typeOf(declarator);
    if (type != Ty::Int && type != Ty::Long)
        return nullptr;
    std::string_view variable = declarator.text;
    if (condition.kind != NodeKind::Binary || condition.text != "<")
        return nullptr;
    if (condition.children[0]->kind != NodeKind::Name || condition.children[0]->text != variable)
        return nullptr;
    if (!stepsByOne(step, variable))
        return nullptr;
    const SyntaxNode &body = *node.children[3];
    if (assignsName(body, variable))
        return nullptr;
    const SyntaxNode &bound = *condition.children[1];
    if (bound.kind == NodeKind::Integer)
        return &bound;
    if (bound.kind != NodeKind::Name || bound.text == variable)
        return nullptr;
    if (scopes_.findBinding(std::string(bound.text)) == nullptr ||
        scopes_.findBinding(std::string(bound.text))->cell)
        return nullptr; // a global could change in any callee
    if (assignsName(body, bound.text) || assignsName(step, bound.text))
        return nullptr;
    if (state_.info != nullptr && state_.info->node != nullptr &&
        lambdaAssigns(*state_.info->node, bound.text))
        return nullptr;
    return &bound;
}

// A 32-bit or 64-bit integer value as i64 (sign extension), so `index + chunk` cannot overflow.
Val CountedLoopEmitter::widen(Val value) {
    if (value.type == Ty::Long)
        return value;
    hir::Type *longT = types_.hirType(Ty::Long);
    return {builder_.conv(types_.hirType(value.type), value.value, longT), Own::Plain, Ty::Long};
}

void CountedLoopEmitter::emitCountedFor(const SyntaxNode &node, const SyntaxNode &boundNode) {
    emitCountedLoop(node.children[0], *node.children[1], *node.children[2], *node.children[3],
                    false, boundNode);
}

// `while (i < bound) { ...; i += 1; }` where the step is the last statement of the body, nothing
// else assigns `i`, the body has no `continue`, and the bound cannot change: the same loop as a
// counted `for`.
const SyntaxNode *CountedLoopEmitter::countedWhileBound(const SyntaxNode &node) {
    if (rt::preemptDisabled() || state_.pollSuppressed || compilerMutation() == 182)
        return nullptr;
    const SyntaxNode &condition = *node.children[0];
    const SyntaxNode &body = *node.children[1];
    if (body.children.empty() || condition.kind != NodeKind::Binary || condition.text != "<")
        return nullptr;
    if (condition.children[0]->kind != NodeKind::Name)
        return nullptr;
    std::string_view variable = condition.children[0]->text;
    const SyntaxNode &step = *body.children.back();
    if (!stepsByOne(step, variable))
        return nullptr;
    const Binding *binding = scopes_.findBinding(std::string(variable));
    if (binding == nullptr || binding->cell ||
        (binding->type != Ty::Int && binding->type != Ty::Long))
        return nullptr;
    for (size_t k = 0; k + 1 < body.children.size(); ++k)
        if (assignsName(*body.children[k], variable) || hasContinue(*body.children[k]))
            return nullptr;
    const SyntaxNode &bound = *condition.children[1];
    if (bound.kind == NodeKind::Integer)
        return &bound;
    if (bound.kind != NodeKind::Name || bound.text == variable)
        return nullptr;
    if (scopes_.findBinding(std::string(bound.text)) == nullptr ||
        scopes_.findBinding(std::string(bound.text))->cell)
        return nullptr;
    for (size_t k = 0; k + 1 < body.children.size(); ++k)
        if (assignsName(*body.children[k], bound.text))
            return nullptr;
    if (state_.info != nullptr && state_.info->node != nullptr &&
        lambdaAssigns(*state_.info->node, bound.text))
        return nullptr;
    return &bound;
}

void CountedLoopEmitter::emitCountedLoop(const SyntaxNode *init, const SyntaxNode &condition,
                                         const SyntaxNode &step, const SyntaxNode &body,
                                         bool stepIsLast, const SyntaxNode &boundNode) {
    scopes_.pushScope();
    if (init != nullptr)
        statements_.emitStatement(*init);
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Block *start = builder_.declareBlock(context_.uniqueName("for.chunk"));
    hir::Block *condBlock = builder_.declareBlock(context_.uniqueName("for.cond"));
    hir::Block *bodyBlock = builder_.declareBlock(context_.uniqueName("for.body"));
    hir::Block *stepBlock = builder_.declareBlock(context_.uniqueName("for.step"));
    hir::Block *doneBlock = builder_.declareBlock(context_.uniqueName("for.chunk.done"));
    hir::Block *pollBlock = builder_.declareBlock(context_.uniqueName("for.poll"));
    hir::Block *endBlock = builder_.declareBlock(context_.uniqueName("for.end"));
    hir::Var *limit = builder_.declareVariable(longT, context_.uniqueName("chunk.limit"),
                                               builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(limit);
    builder_.br(start);
    flow_.startBlock(start);
    emitChunkStart(condition, boundNode, limit);
    builder_.br(condBlock);
    flow_.startBlock(condBlock);
    Val current = widen(expressions_.emitExpression(*condition.children[0]));
    builder_.condBr(builder_.compare(hir::Op::Lt, longT, current.value, limit), bodyBlock,
                    doneBlock);
    flow_.startBlock(bodyBlock);
    state_.loops.push_back({endBlock, stepBlock, state_.scopes.size()});
    emitRoundBody(body, stepIsLast);
    if (!state_.terminated)
        builder_.br(stepBlock);
    state_.loops.pop_back();
    flow_.startBlock(stepBlock);
    statements_.emitStatement(step);
    builder_.br(condBlock);
    flow_.startBlock(doneBlock);
    emitChunkDone(condition, boundNode, pollBlock, start, endBlock);
    flow_.startBlock(endBlock);
    scopes_.popScope();
}

// The end of the chunk that starts at the current index.
void CountedLoopEmitter::emitChunkStart(const SyntaxNode &condition, const SyntaxNode &boundNode,
                                        hir::Var *limit) {
    hir::Type *longT = types_.hirType(Ty::Long);
    Val index = widen(expressions_.emitExpression(*condition.children[0]));
    Val bound = widen(expressions_.emitExpression(boundNode));
    int64_t size = rt::config::kPreemptChunkIterations;
    // a `long` index near its maximum: the end of the chunk wraps below the index; then the chunk
    // ends at the bound
    hir::Value *wanted = builder_.addWrap(longT, index.value, builder_.constSigned(longT, size));
    hir::Value *fits = builder_.compare(hir::Op::Lt, longT, wanted, bound.value);
    hir::Var *end = builder_.declareVariable(longT, context_.uniqueName("chunk.end"),
                                             builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(end);
    builder_.assignTo(builder_.select(longT, fits, wanted, bound.value), end);
    hir::Value *whole = compilerMutation() == 243 // mutation 243: a wrapped chunk end is used
                            ? builder_.constBool(false)
                            : builder_.compare(hir::Op::Lt, longT, wanted, index.value);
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
void CountedLoopEmitter::emitChunkDone(const SyntaxNode &condition, const SyntaxNode &boundNode,
                                       hir::Block *pollBlock, hir::Block *start,
                                       hir::Block *endBlock) {
    hir::Type *longT = types_.hirType(Ty::Long);
    Val after = widen(expressions_.emitExpression(*condition.children[0]));
    Val again = widen(expressions_.emitExpression(boundNode));
    if (compilerMutation() == 183) // mutation 183: the last iteration of a split loop is dropped
        after = {builder_.add(longT, after.value, builder_.constSigned(longT, 1)), Own::Plain,
                 Ty::Long};
    builder_.condBr(builder_.compare(hir::Op::Lt, longT, after.value, again.value), pollBlock,
                    endBlock);
    flow_.startBlock(pollBlock);
    if (compilerMutation() !=
        184) // mutation 184: the outer loop of a split counted loop never polls
        builder_.safepoint();
    builder_.br(start);
}

} // namespace saqut::compiler::emit
