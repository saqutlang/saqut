// The heap cells (objects with one field) of the locals a callback captures, and `this`.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class LambdaEmitter;
class LocalEmitter;
class ScopeEmitter;
class TypeEmitter;

class CellEmitter {
  public:
    CellEmitter(EmitterContext &context, CountingEmitter &counting, LambdaEmitter &lambdas,
                LocalEmitter &locals, ScopeEmitter &scopes, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), counting_(counting), lambdas_(lambdas), locals_(locals),
          scopes_(scopes), types_(types) {}
    Binding makeCell(Ty type, const Val &value, const std::string &name);
    void boxLoopVariable(const frontend::SyntaxNode &loop, Ty element);
    hir::Value *cellObject(const Binding &binding);
    Val readCell(const Binding &binding);
    void storeIntoCell(const Binding &binding, Val value);
    void emptyCell(const Binding &binding);
    hir::Value *thisValue(Ty type);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CountingEmitter &counting_;
    LambdaEmitter &lambdas_;
    LocalEmitter &locals_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
