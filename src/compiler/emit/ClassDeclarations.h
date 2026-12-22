// Classes (DECISIONS.md L-7.5-7.9, docs/heavyir-lowering.md "Function tables"): method functions
// and function tables of every non-generic class. The backend knows no classes:
// a class is an obj whose layout prefix is its base class (`obj Dog : Animal`); a method is a
// function taking the receiver first; `virtual` methods form the class's function table
// (`C.virtual`), an interface is a table of its own, an interface value is anyobj<I>.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class FunctionDeclarations;
class TypeEmitter;

class ClassDeclarations {
  public:
    ClassDeclarations(EmitterContext &context, FunctionDeclarations &functions, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          functions_(functions), types_(types) {}
    void declareClasses();

  private:
    void declareClassTables(const StructInfo &type);
    bool isUnusedStandardClass(const StructInfo &type) const;

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionDeclarations &functions_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
