// ErrorEmitter: see ErrorEmitter.h.
#include "compiler/emit/ErrorEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

hir::Value *ErrorEmitter::kindValue(rt::ErrorKind kind) {
    Ty kindType = Ty::enumOf(context_.program.errorTypeEnum);
    return builder_.constSigned(types_.hirType(kindType), static_cast<int64_t>(kind));
}

hir::Value *ErrorEmitter::noCause() {
    return optionals_.optionalNone(Ty::optionalOf(types_.errorTy()));
}

Val ErrorEmitter::newError(hir::Value *message, hir::Value *kind, hir::Value *code,
                           hir::Value *cause) {
    if (cause == nullptr)
        cause = noCause();
    Ty type = types_.errorTy();
    return {builder_.objNew(types_.hirType(type),
                            {{0, message}, {1, kind}, {2, code}, {3, cause}}),
            Own::Owned, type};
}

Val ErrorEmitter::newError(hir::Value *message, rt::ErrorKind kind) {
    return newError(message, kindValue(kind), builder_.stringConst(""), nullptr);
}

Val ErrorEmitter::wrap(hir::Value *message, hir::Value *cause) {
    Ty type = types_.errorTy();
    hir::Type *objectType = types_.hirType(type);
    hir::Value *kind = builder_.fieldGet(objectType, cause, 1);
    Val code = counting_.makeOwned(
        {builder_.fieldGet(objectType, cause, 2), Own::Borrowed, Ty::String});
    // mutation 1040: a wrapping Error forgets what it wraps
    hir::Value *kept = compilerMutation() == 1040
                           ? noCause()
                           : optionals_.optionalWrap(Ty::optionalOf(type), cause);
    return newError(message, kind, code.value, kept);
}

} // namespace saqut::compiler::emit
