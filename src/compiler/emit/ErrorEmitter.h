// Every value of the built-in Error that compiled code builds goes through here, and every place
// it records on its path (DECISIONS.md K-169). Both happen on failure paths only.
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

    // A new Error object (+1) built at `node`. `message` and `code` are owned; a null `cause`
    // means none.
    Val newError(const frontend::SyntaxNode &node, hir::Value *message, hir::Value *kind,
                 hir::Value *code, hir::Value *cause);
    Val newError(const frontend::SyntaxNode &node, hir::Value *message, rt::ErrorKind kind);
    // `__systemError(message)` of std: the kind and code the failed foreign function left.
    Val systemError(const frontend::SyntaxNode &node, hir::Value *message);
    // `Error("message", cause)`: takes the type and code of `cause`, which is owned.
    Val wrap(const frontend::SyntaxNode &node, hir::Value *message, hir::Value *cause);
    // The path of an Error built at `node` (+1).
    hir::Value *newTrail(const frontend::SyntaxNode &node);
    // `?` at `node`: an Error (+1) with that place added; `error` itself is not changed.
    Val through(const frontend::SyntaxNode &node, hir::Value *error);
    // `error.stack` (+1).
    hir::Value *stackText(hir::Value *error);
    hir::Value *kindValue(rt::ErrorKind kind);
    hir::Value *noCause();

  private:
    // "function (file:line:column)"
    hir::Value *site(const frontend::SyntaxNode &node);

    EmitterContext &context_;
    hir::Builder &builder_;
    CountingEmitter &counting_;
    OptionalEmitter &optionals_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
