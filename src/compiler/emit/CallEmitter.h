// Calls of functions by name.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ArrayEmitter;
class CallSiteEmitter;
class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class ExternEmitter;
class ForeignEmitter;
class FunctionDeclarations;
class IntrinsicEmitter;
class LambdaEmitter;
class LocalEmitter;
class LockGuardEmitter;
class ObjectEmitter;
class ResultEmitter;
class TypeEmitter;

class CallEmitter {
  public:
    CallEmitter(EmitterContext &context, ArrayEmitter &arrays, CallSiteEmitter &callSites,
                ConversionEmitter &conversions, CountingEmitter &counting,
                ExpressionEmitter &expressions, ExternEmitter &externs, ForeignEmitter &foreign,
                FunctionDeclarations &functions, IntrinsicEmitter &intrinsics,
                LambdaEmitter &lambdas, LocalEmitter &locals, LockGuardEmitter &lockGuard,
                ObjectEmitter &objects, ResultEmitter &results, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), roots_(context.roots), arrays_(arrays), callSites_(callSites),
          conversions_(conversions), counting_(counting), expressions_(expressions),
          externs_(externs), foreign_(foreign), functions_(functions), intrinsics_(intrinsics),
          lambdas_(lambdas), locals_(locals), lockGuard_(lockGuard), objects_(objects),
          results_(results), types_(types) {}
    Val emitCall(const frontend::SyntaxNode &node);
    Val emitForeignClose(const frontend::SyntaxNode &node);
    Val emitForeignLoad(const frontend::SyntaxNode &node);
    Val emitCallTo(const frontend::SyntaxNode &node, FunctionInfo &target,
                   const std::vector<const frontend::SyntaxNode *> &argumentNodes);

  private:
    void packVariadic(const FunctionInfo &target,
                      const std::vector<const frontend::SyntaxNode *> &argumentNodes,
                      std::vector<Val> &arguments);

    std::vector<Val> emitArguments(FunctionInfo &callee,
                                   const std::vector<const frontend::SyntaxNode *> &argumentNodes,
                                   const TypeBindings &callBindings);
    void callBuiltin(FunctionInfo &callee, const std::vector<Val> &arguments);
    Val callPrimitive(FunctionInfo &callee, const std::vector<Val> &arguments);
    Val callFunction(const frontend::SyntaxNode &node, FunctionInfo &callee,
                     const TypeBindings &callBindings, const std::vector<Val> &arguments);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    PanicRoots &roots_;
    ArrayEmitter &arrays_;
    CallSiteEmitter &callSites_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    ExternEmitter &externs_;
    ForeignEmitter &foreign_;
    FunctionDeclarations &functions_;
    IntrinsicEmitter &intrinsics_;
    LambdaEmitter &lambdas_;
    LocalEmitter &locals_;
    LockGuardEmitter &lockGuard_;
    ObjectEmitter &objects_;
    ResultEmitter &results_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
