// Module-level variables (DECISIONS.md K-72, L-11.3-11.5). Every global that is not an inlined
// literal const is a `global T @name`. `sqt.init_globals` runs all the initializers and `main`'s
// wrapper calls it first; when `main` returns, the reference globals are released in reverse order.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class OperatorEmitter;
class ScopeEmitter;
class TransferEmitter;
class TypeEmitter;

class GlobalEmitter {
  public:
    GlobalEmitter(EmitterContext &context, ConversionEmitter &conversions,
                  CountingEmitter &counting, ExpressionEmitter &expressions,
                  OperatorEmitter &operators, ScopeEmitter &scopes, TransferEmitter &transfers,
                  TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), roots_(context.roots), conversions_(conversions),
          counting_(counting), expressions_(expressions), operators_(operators), scopes_(scopes),
          transfers_(transfers), types_(types) {}
    hir::Function *initializer() const { return initializer_; } // null when there is no global
    void declareGlobals();
    Val readGlobal(const ModuleValueInfo &info);
    void emitGlobalAssignment(const frontend::SyntaxNode &node, const ModuleValueInfo &info);
    void emitGlobalInitializers();
    void releaseGlobals();

  private:
    void storeIntoGlobal(const ModuleValueInfo &info, Val value, bool isInitialization);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    PanicRoots &roots_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    OperatorEmitter &operators_;
    ScopeEmitter &scopes_;
    TransferEmitter &transfers_;
    TypeEmitter &types_;
    std::unordered_map<const ModuleValueInfo *, hir::GlobalVariable *> globalVariables_; // K-72
    hir::Function *initializer_ = nullptr; // sqt.init_globals
};

} // namespace saqut::compiler::emit
