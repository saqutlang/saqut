// ConversionEmitter: see ConversionEmitter.h.
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cctype>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The one implicit conversion T -> opt<T> (DECISIONS.md L-6.8): `opt_some` keeps the pointer and
// the count, so the ownership does not change.
Val ConversionEmitter::convertTo(Val value, Ty target) {
    if (value.type == target || value.value == nullptr)
        return value;
    if (isClass(target) && isClass(value.type)) // DECISIONS.md L-7.6: base class or interface
        return upcast(value, target);
    if (target.is(TyKind::Optional) && isClass(target.element()) && isClass(value.type) &&
        value.type != target.element())
        value = upcast(value, target.element());
    if (target.is(TyKind::Result)) // T -> success, Error -> failure (DECISIONS.md L-8.5)
        return value.type == types_.errorTy() ? resultFailure(target, value)
                                              : resultSuccess(target, value);
    if (!target.is(TyKind::Optional))
        return value;
    value.value = optionals_.optionalWrap(target, value.value);
    value.type = target;
    return value;
}

// A class value seen as a base class or an interface it implements.
Val ConversionEmitter::upcast(Val value, Ty target) {
    if (isInterface(target)) {
        hir::FnTable *table = types_.methodTable(*target.structInfo());
        value.value = builder_.anyObjectFrom(table, value.value);
    } else {
        value.value = builder_.objView(types_.hirType(target), value.value);
    }
    value.type = target;
    return value;
}

Val ConversionEmitter::resultSuccess(Ty resultType, Val value) {
    Ty valueSlot = Ty::optionalOf(resultType.element());
    value = counting_.makeOwned(convertTo(value, resultType.element()));
    hir::Value *fields =
        builder_.structNew(types_.hirType(resultType),
                           {{0, optionals_.optionalWrap(valueSlot, value.value)},
                            {1, optionals_.optionalNone(Ty::optionalOf(types_.errorTy()))}});
    return {fields, Own::Owned, resultType};
}

Val ConversionEmitter::resultFailure(Ty resultType, Val error) {
    error = counting_.makeOwned(error);
    Ty success = resultType.element() == Ty::Void ? Ty::Bool : resultType.element(); // resultStruct
    hir::Value *fields = builder_.structNew(
        types_.hirType(resultType),
        {{0, optionals_.optionalNone(Ty::optionalOf(success))},
         {1, optionals_.optionalWrap(Ty::optionalOf(types_.errorTy()), error.value)}});
    return {fields, Own::Owned, resultType};
}

} // namespace saqut::compiler::emit
