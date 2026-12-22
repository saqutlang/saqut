// OptionalEmitter: see OptionalEmitter.h.
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cctype>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

hir::TypeDef *OptionalEmitter::optionalStruct(Ty optionalType) {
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
    builder_.addField(definition, "value", types_.hirType(optionalType.element()));
    return definition;
}

hir::Value *OptionalEmitter::optionalNone(Ty optionalType) {
    if (isNativeOptional(optionalType))
        return builder_.constNull(types_.hirType(optionalType));
    return builder_.constZero(types_.hirType(optionalType));
}

// The count of a reference moves into the opt unchanged (opt_some / a struct field).
hir::Value *OptionalEmitter::optionalWrap(Ty optionalType, hir::Value *value) {
    if (isNativeOptional(optionalType))
        return builder_.optSome(types_.hirType(optionalType.element()), value);
    return builder_.structNew(types_.hirType(optionalType),
                              {{0, builder_.constBool(true)}, {1, value}});
}

hir::Value *OptionalEmitter::optionalHas(Ty optionalType, hir::Value *value) {
    if (isNativeOptional(optionalType))
        return builder_.optIs(types_.hirType(optionalType.element()), value);
    return builder_.fieldGet(types_.hirType(optionalType), value, 0);
}

// Borrowed: the opt still owns the value.
hir::Value *OptionalEmitter::optionalGet(Ty optionalType, hir::Value *value) {
    if (isNativeOptional(optionalType))
        return builder_.optUnwrap(types_.hirType(optionalType.element()), value);
    return builder_.fieldGet(types_.hirType(optionalType), value, 1);
}

} // namespace saqut::compiler::emit
