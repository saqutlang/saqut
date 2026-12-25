// ErrorEmitter: see ErrorEmitter.h.
#include "compiler/emit/ErrorEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "frontend/SyntaxTree.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

hir::Value *ErrorEmitter::kindValue(rt::ErrorKind kind) {
    Ty kindType = Ty::enumOf(context_.program.errorTypeEnum);
    return builder_.constSigned(types_.hirType(kindType), static_cast<int64_t>(kind));
}

hir::Value *ErrorEmitter::noCause() {
    return optionals_.optionalNone(Ty::optionalOf(types_.errorTy()));
}

hir::Value *ErrorEmitter::site(const frontend::SyntaxNode &node) {
    const FunctionInfo *function = context_.state.info;
    std::string name = "<global>";
    if (context_.state.constructing != nullptr)
        name = context_.state.constructing->name;
    else if (function != nullptr && function->methodOf != nullptr)
        name = function->methodOf->name + "." + function->name;
    else if (function != nullptr)
        name = function->name;
    const frontend::SourceFile &file = context_.fileOf(node);
    frontend::LineColumn at = file.lineColumn(node.span.begin);
    return builder_.stringConst(name + " (" + file.name() + ":" + std::to_string(at.line) + ":" +
                                std::to_string(at.column) + ")");
}

hir::Value *ErrorEmitter::newTrail(const frontend::SyntaxNode &node) {
    Ty type = types_.fieldType(types_.errorTy(), 4);
    Ty before = types_.fieldType(type, 1);
    hir::Type *count = types_.hirType(Ty::Int);
    return builder_.objNew(types_.hirType(type), {{0, site(node)},
                                                  {1, optionals_.optionalNone(before)},
                                                  {2, builder_.constSigned(count, 1)},
                                                  {3, builder_.constSigned(count, 0)}});
}

Val ErrorEmitter::through(const frontend::SyntaxNode &node, hir::Value *error) {
    hir::Type *type = types_.hirType(types_.errorTy());
    hir::Value *bits =
        builder_.callRuntime(types_.hirType(Ty::Long), "rt_error_through",
                             {builder_.refBits(type, error), site(node)});
    return {builder_.bitsRef(type, bits), Own::Owned, types_.errorTy()};
}

hir::Value *ErrorEmitter::stackText(hir::Value *error) {
    hir::Type *type = types_.hirType(types_.errorTy());
    return builder_.callRuntime(types_.hirType(Ty::String), "rt_error_stack",
                                {builder_.refBits(type, error)});
}

Val ErrorEmitter::newError(const frontend::SyntaxNode &node, hir::Value *message,
                           hir::Value *kind, hir::Value *code, hir::Value *cause) {
    if (cause == nullptr)
        cause = noCause();
    Ty type = types_.errorTy();
    return {builder_.objNew(types_.hirType(type),
                            {{0, message},
                             {1, kind},
                             {2, code},
                             {3, cause},
                             {4, newTrail(node)}}),
            Own::Owned, type};
}

Val ErrorEmitter::newError(const frontend::SyntaxNode &node, hir::Value *message,
                           rt::ErrorKind kind) {
    return newError(node, message, kindValue(kind), builder_.stringConst(""), nullptr);
}

Val ErrorEmitter::systemError(const frontend::SyntaxNode &node, hir::Value *message) {
    hir::Type *kindType = types_.hirType(Ty::enumOf(context_.program.errorTypeEnum));
    hir::Value *kind = builder_.callRuntime(kindType, "rt_ffi_error_kind", {});
    hir::Value *code = builder_.callRuntime(types_.hirType(Ty::String), "rt_ffi_error_code", {});
    return newError(node, message, kind, code, nullptr);
}

Val ErrorEmitter::wrap(const frontend::SyntaxNode &node, hir::Value *message,
                       hir::Value *cause) {
    Ty type = types_.errorTy();
    hir::Type *objectType = types_.hirType(type);
    hir::Value *kind = builder_.fieldGet(objectType, cause, 1);
    Val code = counting_.makeOwned(
        {builder_.fieldGet(objectType, cause, 2), Own::Borrowed, Ty::String});
    // mutation 1040: a wrapping Error forgets what it wraps
    hir::Value *kept = compilerMutation() == 1040
                           ? noCause()
                           : optionals_.optionalWrap(Ty::optionalOf(type), cause);
    return newError(node, message, kind, code.value, kept);
}

} // namespace saqut::compiler::emit
