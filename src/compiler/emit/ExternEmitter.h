// Declarations of extern (runtime) functions.
#pragma once

#include "compiler/emit/EmitterContext.h"
#include "heavyir/RuntimeDeclarations.h"

namespace saqut::compiler::emit {

class TypeEmitter;

class ExternEmitter {
  public:
    ExternEmitter(EmitterContext &context, TypeEmitter &types)
        : context_(context), builder_(context.builder), types_(types) {}
    hir::Function *externFunction(const std::string &name, hir::Type *parameter);
    hir::Function *externFunction(const std::string &name, hir::Type *returnType,
                                  const std::vector<hir::Type *> &parameters);
    // The extern declaration of a runtime function, its signature from RuntimeFunctions.def.
    hir::Function *runtimeExtern(hir::RuntimeId id);

  private:
    hir::Type *runtimeType(hir::RuntimeType type);

    EmitterContext &context_;
    hir::Builder &builder_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
