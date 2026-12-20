// HIR generation: how a language opt<T> is represented (DECISIONS.md L-8.1, DECISIONS.md K-4). HIR's
// own `opt` wraps only references (string, array, obj); an opt of anything else (opt<int>,
// opt<opt<string>>) becomes a value struct {has : bool, value : T} whose zero is "no value". This
// file is the only place that knows the difference.
#include "compiler/HirEmitter.h"

#include <cctype>

namespace saqut::compiler {

bool HirEmitter::isNativeOptional(Ty optionalType) {
    Ty element = optionalType.element();
    return element == Ty::String || element.is(TyKind::Array) || element.is(TyKind::Struct) ||
           element.is(TyKind::Weak);
}

hir::TypeDef *HirEmitter::optionalStruct(Ty optionalType) {
    auto found = optionalStructs_.find(optionalType);
    if (found != optionalStructs_.end())
        return found->second;
    std::string name = "sqt.opt." + tyName(optionalType.element());
    for (char &c : name)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '.')
            c = '_';
    hir::TypeDef *definition = builder_.declareStruct(name);
    builder_.setTypeDebugName(definition, tyName(optionalType));
    optionalStructs_[optionalType] = definition;
    builder_.addField(definition, "has", builder_.boolType());
    builder_.addField(definition, "value", hirType(optionalType.element()));
    return definition;
}

hir::Value *HirEmitter::optionalNone(Ty optionalType) {
    if (isNativeOptional(optionalType))
        return builder_.constNull(hirType(optionalType));
    return builder_.constZero(hirType(optionalType));
}

// The count of a reference moves into the opt unchanged (opt_some / a struct field).
hir::Value *HirEmitter::optionalWrap(Ty optionalType, hir::Value *value) {
    if (isNativeOptional(optionalType))
        return builder_.optSome(hirType(optionalType.element()), value);
    return builder_.structNew(hirType(optionalType), {{0, builder_.constBool(true)}, {1, value}});
}

hir::Value *HirEmitter::optionalHas(Ty optionalType, hir::Value *value) {
    if (isNativeOptional(optionalType))
        return builder_.optIs(hirType(optionalType.element()), value);
    return builder_.fieldGet(hirType(optionalType), value, 0);
}

// Borrowed: the opt still owns the value.
hir::Value *HirEmitter::optionalGet(Ty optionalType, hir::Value *value) {
    if (isNativeOptional(optionalType))
        return builder_.optUnwrap(hirType(optionalType.element()), value);
    return builder_.fieldGet(hirType(optionalType), value, 1);
}

} // namespace saqut::compiler
