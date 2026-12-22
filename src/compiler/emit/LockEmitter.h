// `mutex<T>(v)` and `lock (m as x) { }` (DECISIONS.md K-120/6, K-121/13). The backend knows no
// locks: both are calls of the std class __Mutex (std/sync.sqt); every way out of the block runs
// `unlock`.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class ConversionEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class FunctionDeclarations;
class HandleEmitter;
class LocalEmitter;
class LockGuardEmitter;
class OptionalEmitter;
class ScopeEmitter;
class StatementEmitter;
class TransferEmitter;
class TypeEmitter;

class LockEmitter {
  public:
    LockEmitter(EmitterContext &context, CallSiteEmitter &callSites, ConversionEmitter &conversions,
                CountingEmitter &counting, ExpressionEmitter &expressions, FlowEmitter &flow,
                FunctionDeclarations &functions, HandleEmitter &handles, LocalEmitter &locals,
                LockGuardEmitter &lockGuard, OptionalEmitter &optionals, ScopeEmitter &scopes,
                StatementEmitter &statements, TransferEmitter &transfers, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), callSites_(callSites), conversions_(conversions),
          counting_(counting), expressions_(expressions), flow_(flow), functions_(functions),
          handles_(handles), locals_(locals), lockGuard_(lockGuard), optionals_(optionals),
          scopes_(scopes), statements_(statements), transfers_(transfers), types_(types) {}
    void storeInNewMutex(const frontend::SyntaxNode &node, Val &mutex);
    bool isDirectSlot(Ty type);
    void emitLock(const frontend::SyntaxNode &node);
    hir::Value *unlockValue(const Scope &scope); // null: no `lock` scope

  private:
    bool canBorrowMutex(const frontend::SyntaxNode &node);

    Val acquire(const frontend::SyntaxNode &node, hir::Var *mutex, Ty mutexType, bool borrowed);
    void bindValue(const TypedProgram::MutexMethods &methods, hir::Var *variable, const Val &handle,
                   Ty mutexType, bool direct);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CallSiteEmitter &callSites_;
    ConversionEmitter &conversions_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    FunctionDeclarations &functions_;
    HandleEmitter &handles_;
    LocalEmitter &locals_;
    LockGuardEmitter &lockGuard_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TransferEmitter &transfers_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
