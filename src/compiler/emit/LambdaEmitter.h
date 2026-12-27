// Lambdas (DECISIONS.md L-5, 5.8). A lambda is a separate HIR function whose first parameter is a
// stackref to its environment: a struct with one field per captured outer name. A captured
// variable is a stackref to the caller's $variable; a captured function value is the bound value
// itself. Nothing here allocates or counts: the stack-bound values cannot escape (verifier).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FunctionDeclarations;
class ScopeEmitter;
class TypeEmitter;

class LambdaEmitter {
  public:
    LambdaEmitter(EmitterContext &context, ConversionEmitter &conversions,
                  CountingEmitter &counting, ExpressionEmitter &expressions,
                  FunctionDeclarations &functions, ScopeEmitter &scopes, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), conversions_(conversions), counting_(counting),
          expressions_(expressions), functions_(functions), scopes_(scopes), types_(types) {}
    hir::Value *captureField(int index);
    Val emitLambda(const frontend::SyntaxNode &node);
    void emitDefer(const frontend::SyntaxNode &node); // registers it in the innermost scope
    void runDeferred(const DeferredCall &deferred);   // at one of the ways out of that scope
    hir::Value *selfValue(Ty type);                   // `this`, wherever this body keeps it
    Val readCapture(const Binding &binding);
    void storeIntoCapture(const Binding &binding, Val value);
    Val emitLocalCall(const frontend::SyntaxNode &node);

  private:
    LambdaShape &lambdaShape(FunctionInfo &info);
    Val bindClosure(const frontend::SyntaxNode &node, const std::vector<Binding> &captures);
    std::vector<Binding> capturedBindings(const FunctionInfo &info) const;

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FunctionDeclarations &functions_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
    std::map<InstanceKey, LambdaShape> lambdaShapes_; // per lambda and type bindings
};

} // namespace saqut::compiler::emit
