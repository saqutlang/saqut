// The body of a constructor: an init function that returns the field values as a value struct
// (`C.fields`); `new` makes the object from it in one obj_new, so no half-built object exists.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FunctionDeclarations;
class LocalEmitter;
class OperatorEmitter;
class ParameterEmitter;
class ScopeEmitter;
class TypeEmitter;

class ConstructorEmitter {
  public:
    ConstructorEmitter(EmitterContext &context, ConversionEmitter &conversions,
                       CountingEmitter &counting, ExpressionEmitter &expressions,
                       FunctionDeclarations &functions, LocalEmitter &locals,
                       OperatorEmitter &operators, ParameterEmitter &parameters,
                       ScopeEmitter &scopes, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), conversions_(conversions), counting_(counting),
          expressions_(expressions), functions_(functions), locals_(locals), operators_(operators),
          parameters_(parameters), scopes_(scopes), types_(types) {}
    void beginConstructorBody(Ty classType, bool explicitSuper);
    void storeBaseFields(hir::Value *fields, const StructInfo &base);
    void emitFieldDefaults(const StructInfo &type);
    void emitConstructorReturn();
    static bool startsWithSuper(const FunctionInfo &constructor);
    Val readConstructorField(const frontend::SyntaxNode &node);
    void assignConstructorField(const frontend::SyntaxNode &node);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FunctionDeclarations &functions_;
    LocalEmitter &locals_;
    OperatorEmitter &operators_;
    ParameterEmitter &parameters_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
