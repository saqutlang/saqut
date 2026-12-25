// Using classes (DECISIONS.md L-7.5-7.9): `new`, `super`, `this` and method calls. A method call is
// direct when the method is not virtual; a virtual one goes through the receiver's own function
// table (call_table), an interface call through anyobj<I>.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class CellEmitter;
class ConstructorEmitter;
class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FunctionDeclarations;
class HandleEmitter;
class LockEmitter;
class ParameterEmitter;
class TransferEmitter;
class TypeEmitter;

class ObjectEmitter {
  public:
    ObjectEmitter(EmitterContext &context, CallSiteEmitter &callSites, CellEmitter &cells,
                  ConstructorEmitter &constructors, ConversionEmitter &conversions,
                  CountingEmitter &counting, ExpressionEmitter &expressions,
                  FunctionDeclarations &functions, HandleEmitter &handles, LockEmitter &locks,
                  ParameterEmitter &parameters, TransferEmitter &transfers, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), callSites_(callSites), cells_(cells), constructors_(constructors),
          conversions_(conversions), counting_(counting), expressions_(expressions),
          functions_(functions), handles_(handles), locks_(locks), parameters_(parameters),
          transfers_(transfers), types_(types) {}
    Val emitSuperCall(const frontend::SyntaxNode &node);
    Val emitNew(const frontend::SyntaxNode &node);
    Val emitThis(const frontend::SyntaxNode &node);
    Val emitToString(Ty type, const Val &receiver); // of a value already at hand
    Val emitClassMethodCall(const frontend::SyntaxNode &node);
    // `receiver.method()` without a call node: the calls a for-each over a class makes.
    Val emitWalkerCall(const MethodInfo &method, const Val &receiver);

  private:
    std::vector<Val> initArguments(const frontend::SyntaxNode &node, Ty classType);
    static std::vector<hir::Value *> valuesOf(const std::vector<Val> &values);

    hir::Instruction *dispatchCall(const MethodInfo &method, hir::Type *returnT,
                                   const Val &receiver, Ty ownerType,
                                   const std::vector<hir::Value *> &arguments);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CallSiteEmitter &callSites_;
    CellEmitter &cells_;
    ConstructorEmitter &constructors_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FunctionDeclarations &functions_;
    HandleEmitter &handles_;
    LockEmitter &locks_;
    ParameterEmitter &parameters_;
    TransferEmitter &transfers_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
