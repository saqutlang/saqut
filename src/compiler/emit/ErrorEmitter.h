// Every value of the built-in Error that compiled code builds goes through here (DECISIONS.md
// K-169).
#pragma once

#include "compiler/emit/EmitterContext.h"
#include "runtime/error_kinds.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class OptionalEmitter;
class TypeEmitter;

class ErrorEmitter {
  public:
    ErrorEmitter(EmitterContext &context, CountingEmitter &counting, OptionalEmitter &optionals,
                 TypeEmitter &types)
        : context_(context), builder_(context.builder), counting_(counting), optionals_(optionals),
          types_(types) {}

    // A new Error object (+1). `message` and `code` are owned; a null `cause` means none.
    Val newError(hir::Value *message, hir::Value *kind, hir::Value *code, hir::Value *cause);
    Val newError(hir::Value *message, rt::ErrorKind kind);
    // `Error("message", cause)`: takes the type and code of `cause`, which is owned.
    Val wrap(hir::Value *message, hir::Value *cause);
    hir::Value *kindValue(rt::ErrorKind kind);
    hir::Value *noCause();

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    CountingEmitter &counting_;
    OptionalEmitter &optionals_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
