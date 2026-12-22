// Local variables: their declaration, what a store into them counts and which scope releases them.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class TypeEmitter;

class LocalEmitter {
  public:
    LocalEmitter(EmitterContext &context, CountingEmitter &counting, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), roots_(context.roots), counting_(counting), types_(types) {}
    hir::Var *declareLocal(Ty type, const std::string &name);
    void storeIntoVariable(hir::Var *variable, Val value, bool isDeclaration);
    static bool outlivesSweep(Ty declared); // a panic cleanup cannot find it in the dead heap
    Ty declaredType(const frontend::SyntaxNode &node) const;
    // The scope releases it at its end. `declared`: the type as written, with its `shared` marks.
    void keepReference(hir::Var *variable, Ty type, Ty declared = Ty::Error);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    PanicRoots &roots_;
    CountingEmitter &counting_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
