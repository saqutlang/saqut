// HIR generation: Result<T> (DECISIONS.md L-8.5-8.7). A Result is a value struct
// {value : opt<T>, error : opt<Error>}: it failed when `error` holds a value. Both fields are opt,
// so the struct's zero is a valid (empty) Result and RC releases whatever it holds. A success or
// a failure is built with owned parts (a borrowed one is retained first, rule 6).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

#include <cctype>

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

Ty HirEmitter::errorTy() const { return Ty::structOf(program_.errorStruct); }

hir::TypeDef *HirEmitter::resultStruct(Ty resultType) {
    auto found = resultStructs_.find(resultType);
    if (found != resultStructs_.end())
        return found->second;
    std::string name = "sqt.result." + tyName(resultType.element());
    for (char &c : name)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.')
            c = '_';
    hir::TypeDef *definition = builder_.declareStruct(name);
    builder_.setTypeDebugName(definition, tyName(resultType));
    resultStructs_[resultType] = definition;
    builder_.addField(definition, "value", hirType(Ty::optionalOf(resultType.element())));
    builder_.addField(definition, "error", hirType(Ty::optionalOf(errorTy())));
    return definition;
}

HirEmitter::Val HirEmitter::resultSuccess(Ty resultType, Val value) {
    Ty valueSlot = Ty::optionalOf(resultType.element());
    value = makeOwned(convertTo(value, resultType.element()));
    hir::Value *fields =
        builder_.structNew(hirType(resultType), {{0, optionalWrap(valueSlot, value.value)},
                                                 {1, optionalNone(Ty::optionalOf(errorTy()))}});
    return {fields, Own::Owned, resultType};
}

HirEmitter::Val HirEmitter::resultFailure(Ty resultType, Val error) {
    error = makeOwned(error);
    hir::Value *fields = builder_.structNew(
        hirType(resultType), {{0, optionalNone(Ty::optionalOf(resultType.element()))},
                              {1, optionalWrap(Ty::optionalOf(errorTy()), error.value)}});
    return {fields, Own::Owned, resultType};
}

hir::Value *HirEmitter::resultFailed(Ty resultType, hir::Value *result) {
    Ty errorSlot = Ty::optionalOf(errorTy());
    return optionalHas(errorSlot, builder_.fieldGet(hirType(resultType), result, 1));
}

// Borrowed from the Result.
hir::Value *HirEmitter::resultValue(Ty resultType, hir::Value *result) {
    Ty valueSlot = Ty::optionalOf(resultType.element());
    return optionalGet(valueSlot, builder_.fieldGet(hirType(resultType), result, 0));
}

hir::Value *HirEmitter::resultError(Ty resultType, hir::Value *result) {
    Ty errorSlot = Ty::optionalOf(errorTy());
    return optionalGet(errorSlot, builder_.fieldGet(hirType(resultType), result, 1));
}

// `Error("message")`: a new Error object (+1).
HirEmitter::Val HirEmitter::emitErrorCall(const SyntaxNode &node) {
    Val message = makeOwned(emitExpression(*node.children[1]));
    locate(node);
    Ty type = errorTy();
    return {builder_.objNew(hirType(type), {{0, message.value}}), Own::Owned, type};
}

// `weak(x)`: a new weak box for the class object (+1); the target's count does not change.
HirEmitter::Val HirEmitter::emitWeakCall(const SyntaxNode &node) {
    Val target = emitExpression(*node.children[1]);
    locate(node);
    Ty targetType = typeOf(*node.children[1]);
    hir::Value *box = builder_.weakNew(hirType(targetType), target.value);
    releaseIfOwned(target);
    return {box, Own::Owned, Ty::weakOf(targetType)};
}

// `w.get()`: the target retained (+1) as an opt, null once the target died.
HirEmitter::Val HirEmitter::emitWeakGet(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    Val box = emitExpression(*callee.children[0]);
    locate(node);
    Ty target = typeOf(*callee.children[0]).element();
    hir::Value *value = builder_.weakGet(hirType(target), box.value);
    releaseIfOwned(box);
    return {value, Own::Owned, Ty::optionalOf(target)};
}

// The success value out of a Result held in `left`: moved out when the Result was an owned
// temporary (the value is retained, then the Result released), borrowed otherwise.
HirEmitter::Val HirEmitter::takeResultValue(const Val &left) {
    Ty inner = left.type.element();
    Val value{resultValue(left.type, left.value), isReferenceTy(inner) ? Own::Borrowed : Own::Plain,
              inner};
    if (left.own == Own::Owned) {
        value = makeOwned(value);
        releaseValue(left);
    }
    return value;
}

// `x?`: on failure the function returns the same Error at once (its locals are released, rule 12).
HirEmitter::Val HirEmitter::emitPropagate(const SyntaxNode &node) {
    Val left = spill(emitExpression(*node.children[0]));
    locate(node);
    hir::Block *failed = builder_.declareBlock(uniqueName("propagate.failed"));
    hir::Block *ok = builder_.declareBlock(uniqueName("propagate.ok"));
    hir::Value *condition = resultFailed(left.type, left.value);
    if (compilerMutation() == 61) // mutation 61: a failure is never passed up
        condition = builder_.constBool(false);
    builder_.condBr(condition, failed, ok);
    startBlock(failed);
    Val error{resultError(left.type, left.value), Own::Borrowed, errorTy()};
    Val returned = resultFailure(concrete(state_.info->returnType), error);
    releaseIfOwned(left);
    releaseScopes(0);
    builder_.ret(returned.value);
    startBlock(ok);
    return takeResultValue(left);
}

// `x catch e { ... }` and `x ?? y` on a Result. On the error path an owned Result is kept by a
// hidden local of the block's scope, so `yield` / `return` / `break` release it with the locals.
HirEmitter::Val HirEmitter::emitResultChoice(const SyntaxNode &node, bool isCatch) {
    Ty type = typeOf(node);
    Val left = spill(emitExpression(*node.children[0]));
    locate(node);
    hir::Var *slot = declareLocal(type, isCatch ? "catch.value" : "coalesce.value");
    builder_.markVariableArtificial(slot);
    hir::Block *failed = builder_.declareBlock(uniqueName("result.failed"));
    hir::Block *ok = builder_.declareBlock(uniqueName("result.ok"));
    LazyBlock end{uniqueName("result.end"), nullptr};
    builder_.condBr(resultFailed(left.type, left.value), failed, ok);
    startBlock(ok);
    storeRaw(slot, makeOwned(convertTo(takeResultValue(left), type)));
    builder_.br(useLazy(end));
    startBlock(failed);
    size_t depth = state_.scopes.size();
    pushScope();
    if (left.own == Own::Owned && compilerMutation() != 62) { // mutation 62: the Result leaks
        hir::Var *kept = declareLocal(left.type, "failed");
        builder_.markVariableArtificial(kept);
        storeRaw(kept, left);
        keepReference(kept, left.type);
    }
    if (isCatch) {
        if (!node.text.empty()) { // `e`: borrowed from the Result, which outlives the block
            hir::Var *error = declareLocal(errorTy(), std::string(node.text));
            builder_.setVariableDebugName(error, std::string(node.text));
            storeRaw(error, {resultError(left.type, left.value), Own::Borrowed, errorTy()});
            state_.scopes.back().names[std::string(node.text)] = {error, errorTy()};
        }
        state_.yieldTargets.push_back({slot, type, false, &end, depth});
        emitBlock(*node.children[1], true);
        state_.yieldTargets.pop_back();
    } else {
        Val fallback = emitExpression(*node.children[1]);
        storeRaw(slot, makeOwned(convertTo(fallback, type)));
    }
    popScope();
    if (!state_.terminated)
        builder_.br(useLazy(end));
    finishValueForm(end);
    return readSlot(slot, type);
}

} // namespace saqut::compiler
