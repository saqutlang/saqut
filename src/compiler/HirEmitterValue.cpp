// HIR generation: opt values and control flow used as a value (DECISIONS.md L-6, L-8). A value
// `if` / `else` block / `??` writes its result into a hidden slot: every path stores an owned value
// (a borrowed one is retained) and jumps to the end, where the slot is read once as an owned
// temporary. A loop expression pushes every `yield` into a new array instead.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The one implicit conversion T -> opt<T> (DECISIONS.md L-6.8): `opt_some` keeps the pointer and the
// count, so the ownership does not change.
HirEmitter::Val HirEmitter::convertTo(Val value, Ty target) {
    if (value.type == target || value.value == nullptr)
        return value;
    if (isClass(target) && isClass(value.type)) // DECISIONS.md L-7.6: base class or interface
        return upcast(value, target);
    if (target.is(TyKind::Optional) && isClass(target.element()) && isClass(value.type) &&
        value.type != target.element())
        value = upcast(value, target.element());
    if (target.is(TyKind::Result)) // T -> success, Error -> failure (DECISIONS.md L-8.5)
        return value.type == errorTy() ? resultFailure(target, value)
                                       : resultSuccess(target, value);
    if (!target.is(TyKind::Optional))
        return value;
    value.value = optionalWrap(target, value.value);
    value.type = target;
    return value;
}

HirEmitter::Val HirEmitter::makeOwned(Val value) {
    if (value.own == Own::Borrowed && isReferenceTy(value.type)) {
        retainValue(value);
        value.own = Own::Owned;
    }
    value.fromContainer = false;
    return value;
}

// Stores the present value of `x ?? y` / `x else {}` into its result slot: a borrowed one is retained under the
// slot's epoch stamp (K-109), an owned one clears the stamp.
void HirEmitter::storeSlotBorrow(hir::Var *slot, const Val &value) {
    if (value.own == Own::Borrowed && isReferenceTy(value.type)) {
        builder_.retain(hirType(value.type), value.value, stampOf(slot));
        Val owned = value;
        owned.own = Own::Owned;
        owned.fromContainer = false;
        storeRaw(slot, owned);
        return;
    }
    if (isReferenceTy(value.type)) clearStamp(slot);
    storeRaw(slot, makeOwned(value));
}

// Writes an owned value into a result slot without releasing what was there: the previous value
// already moved out to its consumer.
void HirEmitter::storeRaw(hir::Var *slot, const Val &value) {
    if (state_.boxed.count(slot) != 0)
        builder_.assignTo(builder_.optSome(hirType(value.type), value.value), slot);
    else
        builder_.assignTo(builder_.copy(hirType(value.type), value.value), slot);
}

HirEmitter::Val HirEmitter::readSlot(hir::Var *slot, Ty type) {
    hir::Value *value = slot;
    if (state_.boxed.count(slot) != 0)
        value = builder_.optUnwrap(hirType(type), slot);
    return {value, isReferenceTy(type) ? Own::Owned : Own::Plain, type};
}

// The end block of a value form; when no path reaches it (every branch returned) the code after
// the expression still needs a block of its own.
void HirEmitter::finishValueForm(LazyBlock &end) {
    if (end.block != nullptr) {
        startBlock(end.block);
        return;
    }
    startBlock(builder_.appendBlock(uniqueName("dead")));
}

HirEmitter::Val HirEmitter::emitNull(const SyntaxNode &node) {
    return {optionalNone(typeOf(node)), Own::Plain, typeOf(node)};
}

HirEmitter::Val HirEmitter::emitNullComparison(const SyntaxNode &node) {
    bool nullOnLeft = node.children[0]->kind == NodeKind::Null;
    const SyntaxNode &operand = *node.children[nullOnLeft ? 1 : 0];
    Val value = emitExpression(operand);
    locate(node);
    hir::Value *present = optionalHas(value.type, value.value);
    releaseIfOwned(value);
    if (node.text == "!=")
        return {present, Own::Plain, Ty::Bool};
    return {builder_.unary(hir::Op::Not, hirType(Ty::Bool), present), Own::Plain, Ty::Bool};
}

// `x ?? y` and `x else { ... }`: x is evaluated once; when it holds a value that value is the
// result (moved when x was an owned temporary, retained otherwise).
HirEmitter::Val HirEmitter::emitOptionalChoice(const SyntaxNode &node, bool isElseBlock) {
    Ty type = typeOf(node);
    Ty optionalType = typeOf(*node.children[0]);
    Ty inner = optionalType.element();
    Val left = spill(emitExpression(*node.children[0]));
    locate(node);
    hir::Var *slot = declareLocal(type, isElseBlock ? "else.value" : "coalesce.value");
    builder_.markVariableArtificial(slot);
    hir::Block *present = builder_.declareBlock(uniqueName("opt.some"));
    hir::Block *absent = builder_.declareBlock(uniqueName("opt.none"));
    LazyBlock end{uniqueName("opt.end"), nullptr};
    builder_.condBr(optionalHas(optionalType, left.value), present, absent);
    startBlock(present);
    Val value{optionalGet(optionalType, left.value),
              left.own == Own::Owned ? Own::Owned
                                     : (isReferenceTy(inner) ? Own::Borrowed : Own::Plain),
              inner};
    if (compilerMutation() == 49 && value.own == Own::Borrowed) // mutation 49: no retain
        value.own = Own::Owned;
    storeSlotBorrow(slot, convertTo(value, type));
    builder_.br(useLazy(end));
    startBlock(absent);
    if (state_.localStamps.count(slot) != 0)
        clearStamp(slot); // this path holds an owned value, not a temporary borrow
    if (isElseBlock) {
        state_.yieldTargets.push_back({slot, type, false, &end, state_.scopes.size()});
        emitBlock(*node.children[1], true);
        state_.yieldTargets.pop_back();
    } else {
        Val fallback = emitExpression(*node.children[1]);
        storeRaw(slot, makeOwned(convertTo(fallback, type)));
    }
    if (!state_.terminated)
        builder_.br(useLazy(end));
    finishValueForm(end);
    Val result = readSlot(slot, type);
    auto stamp = state_.localStamps.find(slot);
    if (stamp != state_.localStamps.end())
        result.stamp = stamp->second;
    return result;
}

// A value `if`: every branch ends with yield (or leaves); a missing `else` stores null.
HirEmitter::Val HirEmitter::emitIfExpression(const SyntaxNode &node) {
    Ty type = typeOf(node);
    hir::Var *slot = declareLocal(type, "if.value");
    builder_.markVariableArtificial(slot);
    LazyBlock end{uniqueName("if.value.end"), nullptr};
    state_.yieldTargets.push_back({slot, type, false, &end, state_.scopes.size()});
    const SyntaxNode *current = &node;
    for (;;) {
        Val condition = emitExpression(*current->children[0]);
        hir::Block *thenBlock = builder_.declareBlock(uniqueName("then"));
        hir::Block *elseBlock = builder_.declareBlock(uniqueName("else"));
        builder_.condBr(condition.value, thenBlock, elseBlock);
        startBlock(thenBlock);
        emitBlock(*current->children[1], true);
        if (!state_.terminated)
            builder_.br(useLazy(end));
        startBlock(elseBlock);
        if (current->children.size() < 3) {
            storeRaw(slot, {zeroValue(type), Own::Plain, type}); // the opt's null
            builder_.br(useLazy(end));
            break;
        }
        const SyntaxNode &otherwise = *current->children[2];
        if (otherwise.kind == NodeKind::IfExpression) {
            current = &otherwise;
            continue;
        }
        emitBlock(otherwise, true);
        if (!state_.terminated)
            builder_.br(useLazy(end));
        break;
    }
    state_.yieldTargets.pop_back();
    finishValueForm(end);
    return readSlot(slot, type);
}

// A loop expression: a new array, every `yield` pushes into it. While the loop runs the array is
// one of the scope's locals, so a `return` inside the loop releases it (rule 12).
HirEmitter::Val HirEmitter::emitLoopExpression(const SyntaxNode &node) {
    Ty type = typeOf(node);
    hir::Var *slot = declareLocal(type, "loop.value");
    builder_.markVariableArtificial(slot);
    hir::Value *empty =
        builder_.arrayNew(hirType(type.element()), builder_.constSigned(hirType(Ty::Long), 0));
    storeRaw(slot, {empty, Own::Owned, type});
    if (compilerMutation() != 50) // mutation 50: a return inside leaks the partial array
        keepReference(slot, type);
    state_.yieldTargets.push_back({slot, type, true, nullptr, state_.scopes.size()});
    if (node.kind == NodeKind::WhileExpression)
        emitWhile(node);
    else if (node.kind == NodeKind::ForExpression)
        emitFor(node);
    else
        emitForEach(node);
    state_.yieldTargets.pop_back();
    auto &references = state_.scopes.back().references;
    if (!references.empty() && references.back().variable == slot)
        references.pop_back(); // the result moves to the consumer
    return readSlot(slot, type);
}

void HirEmitter::emitYield(const SyntaxNode &node) {
    const YieldTarget &target = state_.yieldTargets.back();
    Val value = emitExpression(*node.children[0]);
    locate(node);
    Ty wanted = target.isLoop ? target.type.element() : target.type;
    value = makeOwned(convertTo(value, wanted));
    if (target.isLoop) {
        hir::Value *array = builder_.optUnwrap(hirType(target.type), target.slot);
        builder_.arrayPush(hirType(wanted), array, value.value);
        return;
    }
    storeRaw(target.slot, value);
    if (compilerMutation() != 48) // mutation 48: yield leaves the branch locals alive (leak)
        releaseScopes(target.scopeDepth);
    builder_.br(useLazy(*target.end));
    state_.terminated = true;
}

} // namespace saqut::compiler
