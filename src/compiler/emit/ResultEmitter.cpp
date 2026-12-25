// ResultEmitter: see ResultEmitter.h.
#include "compiler/emit/ResultEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

hir::Value *ResultEmitter::resultFailed(Ty resultType, hir::Value *result) {
    Ty errorSlot = Ty::optionalOf(types_.errorTy());
    return optionals_.optionalHas(errorSlot,
                                  builder_.fieldGet(types_.hirType(resultType), result, 1));
}

// Borrowed from the Result.
hir::Value *ResultEmitter::resultValue(Ty resultType, hir::Value *result) {
    Ty valueSlot = Ty::optionalOf(resultType.element());
    return optionals_.optionalGet(valueSlot,
                                  builder_.fieldGet(types_.hirType(resultType), result, 0));
}

hir::Value *ResultEmitter::resultError(Ty resultType, hir::Value *result) {
    Ty errorSlot = Ty::optionalOf(types_.errorTy());
    return optionals_.optionalGet(errorSlot,
                                  builder_.fieldGet(types_.hirType(resultType), result, 1));
}

// `Error(...)`: a new Error object (+1). A wrapping one takes its type and code from the cause.
Val ResultEmitter::emitErrorCall(const SyntaxNode &node) {
    size_t count = node.children.size() - 1;
    Val message = counting_.makeOwned(expressions_.emitExpression(*node.children[1]));
    Ty type = types_.errorTy();
    Ty kindType = Ty::enumOf(context_.program.errorTypeEnum);
    bool wraps = count == 2 && context_.typeOf(*node.children[2]) == type;
    Val second{nullptr, Own::Plain, kindType};
    if (count >= 2) {
        second = expressions_.emitExpression(*node.children[2]);
        if (wraps)
            second = counting_.makeOwned(second);
    }
    Val code{nullptr, Own::Plain, Ty::String};
    if (count == 3)
        code = counting_.makeOwned(expressions_.emitExpression(*node.children[3]));
    context_.locate(node);
    hir::Value *kind = second.value;
    hir::Value *cause = nullptr;
    if (wraps) {
        hir::Type *objectType = types_.hirType(type);
        kind = builder_.fieldGet(objectType, second.value, 1);
        code = counting_.makeOwned(
            {builder_.fieldGet(objectType, second.value, 2), Own::Borrowed, Ty::String});
        // mutation 1040: a wrapping Error forgets what it wraps
        if (compilerMutation() != 1040)
            cause = optionals_.optionalWrap(Ty::optionalOf(type), second.value);
    } else if (count == 1) {
        kind = builder_.constSigned(types_.hirType(kindType), 0);
    }
    if (code.value == nullptr)
        code.value = builder_.stringConst("");
    if (cause == nullptr)
        cause = optionals_.optionalNone(Ty::optionalOf(type));
    return {builder_.objNew(types_.hirType(type),
                            {{0, message.value}, {1, kind}, {2, code.value}, {3, cause}}),
            Own::Owned, type};
}

// `weak(x)`: a new weak box for the class object (+1); the target's count does not change.
Val ResultEmitter::emitWeakCall(const SyntaxNode &node) {
    Val target = expressions_.emitExpression(*node.children[1]);
    context_.locate(node);
    Ty targetType = context_.typeOf(*node.children[1]);
    hir::Value *box = builder_.weakNew(types_.hirType(targetType), target.value);
    counting_.releaseIfOwned(target);
    return {box, Own::Owned, Ty::weakOf(targetType)};
}

// `w.get()`: the target retained (+1) as an opt, null once the target died.
Val ResultEmitter::emitWeakGet(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    Val box = expressions_.emitExpression(*callee.children[0]);
    context_.locate(node);
    Ty target = context_.typeOf(*callee.children[0]).element();
    hir::Value *value = builder_.weakGet(types_.hirType(target), box.value);
    counting_.releaseIfOwned(box);
    return {value, Own::Owned, Ty::optionalOf(target)};
}

// The success value out of a Result held in `left`: moved out when the Result was an owned
// temporary (the value is retained, then the Result released), borrowed otherwise.
Val ResultEmitter::takeResultValue(const Val &left) {
    Ty inner = left.type.element();
    if (inner == Ty::Void) { // there is no value to take, only the Result to drop
        if (left.own == Own::Owned)
            counting_.releaseValue(left);
        return {nullptr, Own::Plain, inner};
    }
    Val value{resultValue(left.type, left.value), isReferenceTy(inner) ? Own::Borrowed : Own::Plain,
              inner};
    if (left.own == Own::Owned) {
        value = counting_.makeOwned(value);
        counting_.releaseValue(left);
    }
    return value;
}

// `x?`: on failure the function returns the same Error at once (its locals are released, rule 12).
Val ResultEmitter::emitPropagate(const SyntaxNode &node) {
    Val left = counting_.spill(expressions_.emitExpression(*node.children[0]));
    context_.locate(node);
    hir::Block *failed = builder_.declareBlock(context_.uniqueName("propagate.failed"));
    hir::Block *ok = builder_.declareBlock(context_.uniqueName("propagate.ok"));
    hir::Value *condition = resultFailed(left.type, left.value);
    if (compilerMutation() == 61) // mutation 61: a failure is never passed up
        condition = builder_.constBool(false);
    builder_.condBr(condition, failed, ok);
    flow_.startBlock(failed);
    Val error{resultError(left.type, left.value), Own::Borrowed, types_.errorTy()};
    Val returned = conversions_.resultFailure(context_.concrete(state_.info->returnType), error);
    counting_.releaseIfOwned(left);
    scopes_.releaseScopes(0);
    builder_.ret(returned.value);
    flow_.startBlock(ok);
    return takeResultValue(left);
}

// `x catch e { ... }` and `x ?? y` on a Result. On the error path an owned Result is kept by a
// hidden local of the block's scope, so `yield` / `return` / `break` release it with the locals.
Val ResultEmitter::emitResultChoice(const SyntaxNode &node, bool isCatch) {
    Ty type = context_.typeOf(node);
    Val evaluated = expressions_.emitExpression(*node.children[0]);
    // `e` is borrowed from the Result: a `catch` block that assigns must not free it
    if (isCatch && expressions_.mayAssign(*node.children[1]))
        evaluated = counting_.keepAsRead(evaluated);
    Val left = counting_.spill(evaluated);
    context_.locate(node);
    // a `Result<void>` or a statement gives no value: no slot
    hir::Var *slot = nullptr;
    if (type != Ty::Void) {
        slot = locals_.declareLocal(type, isCatch ? "catch.value" : "coalesce.value");
        builder_.markVariableArtificial(slot);
    }
    hir::Block *failed = builder_.declareBlock(context_.uniqueName("result.failed"));
    hir::Block *ok = builder_.declareBlock(context_.uniqueName("result.ok"));
    LazyBlock end{context_.uniqueName("result.end"), nullptr};
    hir::Value *condition = resultFailed(left.type, left.value);
    if (slot == nullptr && compilerMutation() == 340) // mutation 340: the failure is not seen
        condition = builder_.constBool(false);
    builder_.condBr(condition, failed, ok);
    flow_.startBlock(ok);
    Val success = takeResultValue(left);
    if (slot != nullptr)
        counting_.storeRaw(slot, counting_.makeOwned(conversions_.convertTo(success, type)));
    else if (success.value != nullptr && compilerMutation() != 968) // mutation 968: it leaks
        counting_.releaseIfOwned(success);
    builder_.br(flow_.useLazy(end));
    flow_.startBlock(failed);
    size_t depth = state_.scopes.size();
    scopes_.pushScope();
    if (left.own == Own::Owned && compilerMutation() != 62) { // mutation 62: the Result leaks
        hir::Var *kept = locals_.declareLocal(left.type, "failed");
        builder_.markVariableArtificial(kept);
        counting_.storeRaw(kept, left);
        locals_.keepReference(kept, left.type);
    }
    if (isCatch) {
        if (!node.text.empty()) { // `e`: borrowed from the Result, which outlives the block
            hir::Var *error = locals_.declareLocal(types_.errorTy(), std::string(node.text));
            builder_.setVariableDebugName(error, std::string(node.text));
            counting_.storeRaw(
                error, {resultError(left.type, left.value), Own::Borrowed, types_.errorTy()});
            state_.scopes.back().names[std::string(node.text)] = {error, types_.errorTy()};
        }
        state_.yieldTargets.push_back({slot, type, false, &end, depth});
        statements_.emitBlock(*node.children[1], true);
        state_.yieldTargets.pop_back();
    } else {
        Val fallback = expressions_.emitExpression(*node.children[1]);
        counting_.storeRaw(slot, counting_.makeOwned(conversions_.convertTo(fallback, type)));
    }
    scopes_.popScope();
    if (!state_.terminated)
        builder_.br(flow_.useLazy(end));
    flow_.finishValueForm(end);
    if (slot == nullptr)
        return {nullptr, Own::Plain, type};
    return counting_.readSlot(slot, type);
}

} // namespace saqut::compiler::emit
