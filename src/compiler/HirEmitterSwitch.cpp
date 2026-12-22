// HIR generation: enums and switch (DECISIONS.md L-6.4, 6.6, 7.8). An enum is an i32. A switch
// evaluates its subject once (kept in a hidden local of a scope around the switch, so a string
// subject is released on every way out) and tests the cases in order; there is no fallthrough.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"
#include "frontend/SyntaxTree.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

HirEmitter::Val HirEmitter::emitEnumValue(const SyntaxNode &node) {
    Ty type = typeOf(node);
    int64_t value = program_.enumValues.at(&node);
    return {builder_.constSigned(hirType(type), value), Own::Plain, type};
}

// `Color.from(n)`: a success when n is one of the member values, else an Error.
HirEmitter::Val HirEmitter::emitEnumFrom(const SyntaxNode &node) {
    Ty resultType = typeOf(node);
    Ty enumType = resultType.element();
    hir::Type *intT = hirType(Ty::Int);
    Val number = emitExpression(*node.children[1]);
    locate(node);
    hir::Value *valid = builder_.constBool(false);
    for (const EnumMember &member : enumType.enumInfo()->members)
        valid = builder_.bitOr(
            hirType(Ty::Bool), valid,
            builder_.compare(Op::Eq, intT, number.value, builder_.constSigned(intT, member.value)));
    if (compilerMutation() == 65) // mutation 65: every int is accepted
        valid = builder_.constBool(true);
    hir::Var *slot = declareLocal(resultType, "from.value");
    builder_.markVariableArtificial(slot);
    hir::Var *kept =
        builder_.declareVariable(intT, uniqueName("from.n"), builder_.constSigned(intT, 0));
    builder_.markVariableArtificial(kept);
    builder_.assignTo(builder_.copy(intT, number.value), kept);
    hir::Block *good = builder_.declareBlock(uniqueName("from.ok"));
    hir::Block *bad = builder_.declareBlock(uniqueName("from.bad"));
    hir::Block *end = builder_.declareBlock(uniqueName("from.end"));
    builder_.condBr(valid, good, bad);
    startBlock(good);
    storeRaw(slot, resultSuccess(resultType, {kept, Own::Plain, enumType}));
    builder_.br(end);
    startBlock(bad);
    hir::Value *message =
        builder_.stringConst("the value is not a member of " + enumType.enumInfo()->name);
    Val error{builder_.objNew(hirType(errorTy()), {{0, message}}), Own::Owned, errorTy()};
    storeRaw(slot, resultFailure(resultType, error));
    builder_.br(end);
    startBlock(end);
    return readSlot(slot, resultType);
}

// The test `subject == value` of one case value (a constant).
hir::Value *HirEmitter::caseMatches(const Val &subject, const SyntaxNode &value) {
    Val constant = emitExpression(value);
    if (subject.type == Ty::String)
        return builder_.stringEq(subject.value, constant.value);
    return builder_.compare(Op::Eq, hirType(subject.type), subject.value, constant.value);
}

// Statement and value form. `slot` is null for a statement; a value switch stores null when no
// case matched and it is not complete.
void HirEmitter::emitSwitchCases(const SyntaxNode &node, hir::Var *slot, Ty type, LazyBlock &end) {
    pushScope();
    Ty subjectType = typeOf(*node.children[0]);
    Val subject = emitExpression(*node.children[0]);
    hir::Var *kept = declareLocal(subjectType, "switch.subject");
    builder_.markVariableArtificial(kept);
    storeIntoVariable(kept, subject, true);
    keepReference(kept, subjectType);
    const SyntaxNode *defaultCase = nullptr;
    size_t depth = state_.scopes.size();
    auto body = [&](const SyntaxNode &item) {
        if (slot != nullptr)
            state_.yieldTargets.push_back({slot, type, false, &end, depth});
        emitBlock(*item.children.back(), true);
        if (slot != nullptr)
            state_.yieldTargets.pop_back();
        if (!state_.terminated) {
            releaseScopes(depth - 1); // the subject's scope
            builder_.br(useLazy(end));
        }
    };
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &item = *node.children[i];
        if (item.text == "default") {
            defaultCase = &item;
            continue;
        }
        Val current = readBinding({kept, subjectType});
        hir::Value *match = builder_.constBool(false);
        for (size_t v = 0; v + 1 < item.children.size(); ++v) {
            if (compilerMutation() == 66 && v > 0)
                break; // mutation 66: `case 2, 3` tests only its first value
            match =
                builder_.bitOr(hirType(Ty::Bool), match, caseMatches(current, *item.children[v]));
        }
        hir::Block *taken = builder_.declareBlock(uniqueName("case"));
        hir::Block *next = builder_.declareBlock(uniqueName("case.next"));
        builder_.condBr(match, taken, next);
        startBlock(taken);
        body(item);
        startBlock(next);
    }
    if (defaultCase != nullptr) {
        body(*defaultCase);
    } else {
        if (slot != nullptr && type.is(TyKind::Optional))
            storeRaw(slot, {zeroValue(type), Own::Plain, type}); // no case matched: null
        releaseScopes(depth - 1);
        builder_.br(useLazy(end));
        state_.terminated = true;
    }
    state_.scopes.pop_back(); // every path above released the subject itself
}

void HirEmitter::emitSwitchStatement(const SyntaxNode &node) {
    LazyBlock end{uniqueName("switch.end"), nullptr};
    emitSwitchCases(node, nullptr, Ty::Void, end);
    if (end.block != nullptr)
        startBlock(end.block);
    else
        state_.terminated = true;
}

HirEmitter::Val HirEmitter::emitSwitchExpression(const SyntaxNode &node) {
    Ty type = typeOf(node);
    hir::Var *slot = declareLocal(type, "switch.value");
    builder_.markVariableArtificial(slot);
    LazyBlock end{uniqueName("switch.value.end"), nullptr};
    emitSwitchCases(node, slot, type, end);
    finishValueForm(end);
    return readSlot(slot, type);
}

} // namespace saqut::compiler
