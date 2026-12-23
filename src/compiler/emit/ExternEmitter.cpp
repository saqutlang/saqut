// ExternEmitter: see ExternEmitter.h.
#include "compiler/emit/ExternEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdlib>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

hir::Function *ExternEmitter::externFunction(const std::string &name, hir::Type *parameter) {
    return externFunction(name, builder_.voidType(), {parameter});
}

hir::Function *ExternEmitter::externFunction(const std::string &name, hir::Type *returnType,
                                             const std::vector<hir::Type *> &parameters) {
    if (hir::Function *existing = builder_.findFunction(name))
        return existing;
    return builder_.declareExternFunction(name, returnType, parameters);
}

hir::Function *ExternEmitter::runtimeExtern(hir::RuntimeId id) {
    const hir::RuntimeFunction &function = hir::runtimeFunction(id);
    std::vector<hir::Type *> parameters;
    for (size_t i = 0; i < function.parameterCount(); ++i)
        parameters.push_back(runtimeType(function.parameters[i]));
    return externFunction(function.name, runtimeType(function.result), parameters);
}

// The HeavyIR type of the words that the runtime functions declared by the emitter use.
hir::Type *ExternEmitter::runtimeType(hir::RuntimeType type) {
    switch (type) {
    case hir::RuntimeType::VOID:
        return builder_.voidType();
    case hir::RuntimeType::I32:
        return types_.hirType(Ty::Int);
    case hir::RuntimeType::F64:
        return types_.hirType(Ty::Double);
    case hir::RuntimeType::DEC:
        return types_.hirType(Ty::Decimal);
    case hir::RuntimeType::STRING:
        return builder_.stringType();
    default:
        std::abort(); // a new word needs its case here
    }
}

} // namespace saqut::compiler::emit
