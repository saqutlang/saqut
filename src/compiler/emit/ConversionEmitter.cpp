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
        return value.type == errorTy() ? resultFailure(target, value)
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
    hir::Value *fields = builder_.structNew(
        types_.hirType(resultType), {{0, optionals_.optionalWrap(valueSlot, value.value)},
                                     {1, optionals_.optionalNone(Ty::optionalOf(errorTy()))}});
    return {fields, Own::Owned, resultType};
}

Val ConversionEmitter::resultFailure(Ty resultType, Val error) {
    error = counting_.makeOwned(error);
    hir::Value *fields =
        builder_.structNew(types_.hirType(resultType),
                           {{0, optionals_.optionalNone(Ty::optionalOf(resultType.element()))},
                            {1, optionals_.optionalWrap(Ty::optionalOf(errorTy()), error.value)}});
    return {fields, Own::Owned, resultType};
}

hir::TypeDef *ConversionEmitter::resultStruct(Ty resultType) {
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
    builder_.addField(definition, "value", types_.hirType(Ty::optionalOf(resultType.element())));
    builder_.addField(definition, "error", types_.hirType(Ty::optionalOf(errorTy())));
    return definition;
}

Ty ConversionEmitter::errorTy() const { return Ty::structOf(program_.errorStruct); }

} // namespace saqut::compiler::emit
