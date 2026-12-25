// SwitchEmitter: see SwitchEmitter.h.
#include "compiler/emit/SwitchEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

Val SwitchEmitter::emitEnumValue(const SyntaxNode &node) {
    Ty type = context_.typeOf(node);
    int64_t value = program_.enumValues.at(&node);
    return {builder_.constSigned(types_.hirType(type), value), Own::Plain, type};
}

// `Color.from(n)`: a success when n is one of the member values, else an Error.
Val SwitchEmitter::emitEnumFrom(const SyntaxNode &node) {
    Ty resultType = context_.typeOf(node);
    Ty enumType = resultType.element();
    hir::Type *intT = types_.hirType(Ty::Int);
    Val number = expressions_.emitExpression(*node.children[1]);
    context_.locate(node);
    hir::Value *valid = builder_.constBool(false);
    for (const EnumMember &member : enumType.enumInfo()->members)
        valid = builder_.bitOr(
            types_.hirType(Ty::Bool), valid,
            builder_.compare(Op::Eq, intT, number.value, builder_.constSigned(intT, member.value)));
    if (compilerMutation() == 65) // mutation 65: every int is accepted
        valid = builder_.constBool(true);
    hir::Var *slot = locals_.declareLocal(resultType, "from.value");
    builder_.markVariableArtificial(slot);
    hir::Var *kept = builder_.declareVariable(intT, context_.uniqueName("from.n"),
                                              builder_.constSigned(intT, 0));
    builder_.markVariableArtificial(kept);
    builder_.assignTo(builder_.copy(intT, number.value), kept);
    hir::Block *good = builder_.declareBlock(context_.uniqueName("from.ok"));
    hir::Block *bad = builder_.declareBlock(context_.uniqueName("from.bad"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("from.end"));
    builder_.condBr(valid, good, bad);
    flow_.startBlock(good);
    counting_.storeRaw(slot, conversions_.resultSuccess(resultType, {kept, Own::Plain, enumType}));
    builder_.br(end);
    flow_.startBlock(bad);
    hir::Value *message =
        builder_.stringConst("the value is not a member of " + enumType.enumInfo()->name);
    // ErrorType.InvalidData
    hir::Value *kind = builder_.constSigned(intT, 7);
    Val error{builder_.objNew(types_.hirType(types_.errorTy()),
                              {{0, message},
                               {1, kind},
                               {2, builder_.stringConst("")},
                               {3, builder_.constNull(types_.hirType(Ty::optionalOf(types_.errorTy())))}}),
              Own::Owned, types_.errorTy()};
    counting_.storeRaw(slot, conversions_.resultFailure(resultType, error));
    builder_.br(end);
    flow_.startBlock(end);
    return counting_.readSlot(slot, resultType);
}

// The test `subject == value` of one case value (a constant).
hir::Value *SwitchEmitter::caseMatches(const Val &subject, const SyntaxNode &value) {
    Val constant = expressions_.emitExpression(value);
    if (subject.type == Ty::String)
        return builder_.stringEq(subject.value, constant.value);
    return builder_.compare(Op::Eq, types_.hirType(subject.type), subject.value, constant.value);
}

// Statement and value form. `slot` is null for a statement; a value switch stores null when no
// case matched and it is not complete.
void SwitchEmitter::emitSwitchCases(const SyntaxNode &node, hir::Var *slot, Ty type,
                                    LazyBlock &end) {
    scopes_.pushScope();
    Ty subjectType = context_.typeOf(*node.children[0]);
    Val subject = expressions_.emitExpression(*node.children[0]);
    hir::Var *kept = locals_.declareLocal(subjectType, "switch.subject");
    builder_.markVariableArtificial(kept);
    locals_.storeIntoVariable(kept, subject, true);
    locals_.keepReference(kept, subjectType);
    const SyntaxNode *defaultCase = nullptr;
    size_t depth = state_.scopes.size();
    auto body = [&](const SyntaxNode &item) {
        if (slot != nullptr)
            // a `yield` leaves the switch: the subject's scope dies with the case's
            state_.yieldTargets.push_back({slot, type, false, &end, depth - 1});
        statements_.emitBlock(*item.children.back(), true);
        if (slot != nullptr)
            state_.yieldTargets.pop_back();
        if (!state_.terminated) {
            scopes_.releaseScopes(depth - 1); // the subject's scope
            builder_.br(flow_.useLazy(end));
        }
    };
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &item = *node.children[i];
        if (item.text == "default") {
            defaultCase = &item;
            continue;
        }
        Val current = scopes_.readBinding({kept, subjectType});
        hir::Value *match = builder_.constBool(false);
        for (size_t v = 0; v + 1 < item.children.size(); ++v) {
            if (compilerMutation() == 66 && v > 0)
                break; // mutation 66: `case 2, 3` tests only its first value
            match = builder_.bitOr(types_.hirType(Ty::Bool), match,
                                   caseMatches(current, *item.children[v]));
        }
        hir::Block *taken = builder_.declareBlock(context_.uniqueName("case"));
        hir::Block *next = builder_.declareBlock(context_.uniqueName("case.next"));
        builder_.condBr(match, taken, next);
        flow_.startBlock(taken);
        body(item);
        flow_.startBlock(next);
    }
    if (defaultCase != nullptr) {
        body(*defaultCase);
    } else {
        if (slot != nullptr && type.is(TyKind::Optional))
            counting_.storeRaw(slot,
                               {types_.zeroValue(type), Own::Plain, type}); // no case matched: null
        scopes_.releaseScopes(depth - 1);
        builder_.br(flow_.useLazy(end));
        state_.terminated = true;
    }
    state_.scopes.pop_back(); // every path above released the subject itself
}

void SwitchEmitter::emitSwitchStatement(const SyntaxNode &node) {
    LazyBlock end{context_.uniqueName("switch.end"), nullptr};
    emitSwitchCases(node, nullptr, Ty::Void, end);
    if (end.block != nullptr)
        flow_.startBlock(end.block);
    else
        state_.terminated = true;
}

Val SwitchEmitter::emitSwitchExpression(const SyntaxNode &node) {
    Ty type = context_.typeOf(node);
    hir::Var *slot = locals_.declareLocal(type, "switch.value");
    builder_.markVariableArtificial(slot);
    LazyBlock end{context_.uniqueName("switch.value.end"), nullptr};
    emitSwitchCases(node, slot, type, end);
    flow_.finishValueForm(end);
    return counting_.readSlot(slot, type);
}

} // namespace saqut::compiler::emit
