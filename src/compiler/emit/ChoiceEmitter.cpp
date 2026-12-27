// ChoiceEmitter: see ChoiceEmitter.h.
#include "compiler/emit/ChoiceEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/ForEachEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/LoopEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val ChoiceEmitter::emitNull(const SyntaxNode &node) {
    return {optionals_.optionalNone(context_.typeOf(node)), Own::Plain, context_.typeOf(node)};
}

// An owned value stays owned (the count is that of the value); a borrowed one stays borrowed.
Val ChoiceEmitter::unwrapNarrowed(Val optional, Ty optionalType) {
    Ty inner = optionalType.element();
    optional.value = optionals_.optionalGet(optionalType, optional.value);
    optional.type = inner;
    if (optional.own != Own::Owned)
        optional.own = isReferenceTy(inner) ? Own::Borrowed : Own::Plain;
    if (compilerMutation() == 1448 && optional.own == Own::Borrowed) // mutation 1448: no retain
        optional.own = Own::Owned;
    return optional;
}

Val ChoiceEmitter::emitNullComparison(const SyntaxNode &node) {
    bool nullOnLeft = node.children[0]->kind == NodeKind::Null;
    const SyntaxNode &operand = *node.children[nullOnLeft ? 1 : 0];
    Val value = expressions_.emitExpression(operand);
    context_.locate(node);
    hir::Value *present = optionals_.optionalHas(value.type, value.value);
    counting_.releaseIfOwned(value);
    if (node.text == "!=")
        return {present, Own::Plain, Ty::Bool};
    return {builder_.unary(hir::Op::Not, types_.hirType(Ty::Bool), present), Own::Plain, Ty::Bool};
}

// `x ?? y` and `x else { ... }`: x is evaluated once; when it holds a value that value is the
// result (moved when x was an owned temporary, retained otherwise).
Val ChoiceEmitter::emitOptionalChoice(const SyntaxNode &node, bool isElseBlock) {
    Ty type = context_.typeOf(node);
    Ty optionalType = context_.typeOf(*node.children[0]);
    Ty inner = optionalType.element();
    Val left = counting_.spill(expressions_.emitExpression(*node.children[0]));
    context_.locate(node);
    hir::Var *slot = nullptr; // an `else` statement keeps no value
    if (type != Ty::Void) {
        slot = locals_.declareLocal(type, isElseBlock ? "else.value" : "coalesce.value");
        builder_.markVariableArtificial(slot);
    }
    hir::Block *present = builder_.declareBlock(context_.uniqueName("opt.some"));
    hir::Block *absent = builder_.declareBlock(context_.uniqueName("opt.none"));
    LazyBlock end{context_.uniqueName("opt.end"), nullptr};
    builder_.condBr(optionals_.optionalHas(optionalType, left.value), present, absent);
    flow_.startBlock(present);
    Val value{optionals_.optionalGet(optionalType, left.value),
              left.own == Own::Owned ? Own::Owned
                                     : (isReferenceTy(inner) ? Own::Borrowed : Own::Plain),
              inner};
    if (compilerMutation() == 49 && value.own == Own::Borrowed) // mutation 49: no retain
        value.own = Own::Owned;
    if (slot != nullptr)
        counting_.storeSlotBorrow(slot, conversions_.convertTo(value, type));
    else if (compilerMutation() != 968)
        counting_.releaseIfOwned(value);
    builder_.br(flow_.useLazy(end));
    flow_.startBlock(absent);
    if (slot != nullptr && state_.localStamps.count(slot) != 0)
        counting_.clearStamp(slot); // this path holds an owned value, not a temporary borrow
    if (isElseBlock) {
        state_.yieldTargets.push_back({slot, type, false, &end, state_.scopes.size()});
        statements_.emitBlock(*node.children[1], true);
        state_.yieldTargets.pop_back();
    } else {
        Val fallback = expressions_.emitExpression(*node.children[1]);
        counting_.storeRaw(slot, counting_.makeOwned(conversions_.convertTo(fallback, type)));
    }
    if (!state_.terminated)
        builder_.br(flow_.useLazy(end));
    flow_.finishValueForm(end);
    if (slot == nullptr)
        return {nullptr, Own::Plain, type};
    Val result = counting_.readSlot(slot, type);
    auto stamp = state_.localStamps.find(slot);
    if (stamp != state_.localStamps.end())
        result.stamp = stamp->second;
    return result;
}

// A value `if`: every branch ends with yield (or leaves); a missing `else` stores null.
Val ChoiceEmitter::emitIfExpression(const SyntaxNode &node) {
    Ty type = context_.typeOf(node);
    hir::Var *slot = locals_.declareLocal(type, "if.value");
    builder_.markVariableArtificial(slot);
    LazyBlock end{context_.uniqueName("if.value.end"), nullptr};
    state_.yieldTargets.push_back({slot, type, false, &end, state_.scopes.size()});
    const SyntaxNode *current = &node;
    for (;;) {
        Val condition = expressions_.emitExpression(*current->children[0]);
        hir::Block *thenBlock = builder_.declareBlock(context_.uniqueName("then"));
        hir::Block *elseBlock = builder_.declareBlock(context_.uniqueName("else"));
        builder_.condBr(condition.value, thenBlock, elseBlock);
        flow_.startBlock(thenBlock);
        statements_.emitBlock(*current->children[1], true);
        if (!state_.terminated)
            builder_.br(flow_.useLazy(end));
        flow_.startBlock(elseBlock);
        if (current->children.size() < 3) {
            counting_.storeRaw(slot, {types_.zeroValue(type), Own::Plain, type}); // the opt's null
            builder_.br(flow_.useLazy(end));
            break;
        }
        const SyntaxNode &otherwise = *current->children[2];
        if (otherwise.kind == NodeKind::IfExpression) {
            current = &otherwise;
            continue;
        }
        statements_.emitBlock(otherwise, true);
        if (!state_.terminated)
            builder_.br(flow_.useLazy(end));
        break;
    }
    state_.yieldTargets.pop_back();
    flow_.finishValueForm(end);
    return counting_.readSlot(slot, type);
}

// A loop expression: a new array, every `yield` pushes into it. While the loop runs the array is
// one of the scope's locals, so a `return` inside the loop releases it (rule 12).
Val ChoiceEmitter::emitLoopExpression(const SyntaxNode &node) {
    Ty type = context_.typeOf(node);
    hir::Var *slot = locals_.declareLocal(type, "loop.value");
    builder_.markVariableArtificial(slot);
    hir::Value *empty = builder_.arrayNew(types_.hirType(type.element()),
                                          builder_.constSigned(types_.hirType(Ty::Long), 0));
    counting_.storeRaw(slot, {empty, Own::Owned, type});
    if (compilerMutation() != 50) // mutation 50: a return inside leaks the partial array
        locals_.keepReference(slot, type);
    state_.yieldTargets.push_back({slot, type, true, nullptr, state_.scopes.size()});
    if (node.kind == NodeKind::WhileExpression)
        loops_.emitWhile(node);
    else if (node.kind == NodeKind::ForExpression)
        loops_.emitFor(node);
    else
        forEach_.emitForEach(node);
    state_.yieldTargets.pop_back();
    auto &references = state_.scopes.back().references;
    if (!references.empty() && references.back().variable == slot)
        references.pop_back(); // the result moves to the consumer
    return counting_.readSlot(slot, type);
}

void ChoiceEmitter::emitYield(const SyntaxNode &node) {
    // A copy: a value expression inside the value grows the list and moves its elements.
    const YieldTarget target = state_.yieldTargets.back();
    Val value = expressions_.emitExpression(*node.children[0]);
    context_.locate(node);
    if (target.slot == nullptr) { // a `catch` / `else` statement drops the value
        counting_.releaseIfOwned(value);
        if (compilerMutation() != 969) // mutation 969: the branch locals stay alive (leak)
            scopes_.releaseScopes(target.scopeDepth);
        builder_.br(flow_.useLazy(*target.end));
        state_.terminated = true;
        return;
    }
    Ty wanted = target.isLoop ? target.type.element() : target.type;
    value = counting_.makeOwned(conversions_.convertTo(value, wanted));
    if (target.isLoop) {
        hir::Value *array = builder_.optUnwrap(types_.hirType(target.type), target.slot);
        builder_.arrayPush(types_.hirType(wanted), array, value.value);
        return;
    }
    counting_.storeRaw(target.slot, value);
    if (compilerMutation() != 48) // mutation 48: yield leaves the branch locals alive (leak)
        scopes_.releaseScopes(target.scopeDepth);
    builder_.br(flow_.useLazy(*target.end));
    state_.terminated = true;
}

} // namespace saqut::compiler::emit
