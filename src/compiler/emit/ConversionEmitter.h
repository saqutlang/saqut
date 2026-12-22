// The implicit conversions of a value to the type that receives it.
// A subclass where its base is expected is the same reference seen as the base (obj_view); a
// class where an interface is expected becomes anyobj<I> (anyobj_from). Neither changes a count:
// the value keeps its ownership.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class OptionalEmitter;
class TypeEmitter;

class ConversionEmitter {
  public:
    ConversionEmitter(EmitterContext &context, CountingEmitter &counting,
                      OptionalEmitter &optionals, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          counting_(counting), optionals_(optionals), types_(types) {}
    Val convertTo(Val value, Ty target);
    Val upcast(Val value, Ty target);
    Val resultSuccess(Ty resultType, Val value);
    Val resultFailure(Ty resultType, Val error);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    CountingEmitter &counting_;
    OptionalEmitter &optionals_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
