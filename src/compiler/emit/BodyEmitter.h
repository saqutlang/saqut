// One HIR function body from its queue entry, and the `main` wrapper.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class CallbackEmitter;
class ConstructorEmitter;
class FlowEmitter;
class ForeignEmitter;
class FunctionDeclarations;
class GlobalEmitter;
class OwnedParameterAnalysis;
class ParameterEmitter;
class ScopeEmitter;
class StatementEmitter;
class TypeEmitter;

class BodyEmitter {
  public:
    BodyEmitter(EmitterContext &context, CallSiteEmitter &callSites, CallbackEmitter &callbacks,
                ConstructorEmitter &constructors, FlowEmitter &flow, ForeignEmitter &foreign,
                FunctionDeclarations &functions, GlobalEmitter &globals,
                OwnedParameterAnalysis &ownedAnalysis, ParameterEmitter &parameters,
                ScopeEmitter &scopes, StatementEmitter &statements, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), fileId_(context.fileId), roots_(context.roots),
          callSites_(callSites), callbacks_(callbacks), constructors_(constructors), flow_(flow),
          foreign_(foreign), functions_(functions), globals_(globals),
          ownedAnalysis_(ownedAnalysis), parameters_(parameters), scopes_(scopes),
          statements_(statements), types_(types) {}
    void emitFunction(const PendingBody &body);
    void emitMainWrapper();

  private:
    void emitImplicitInit(const PendingBody &body);

    void bindSignature(const PendingBody &body, FunctionInfo &info);

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    unsigned &fileId_;
    PanicRoots &roots_;
    CallSiteEmitter &callSites_;
    CallbackEmitter &callbacks_;
    ConstructorEmitter &constructors_;
    FlowEmitter &flow_;
    ForeignEmitter &foreign_;
    FunctionDeclarations &functions_;
    GlobalEmitter &globals_;
    OwnedParameterAnalysis &ownedAnalysis_;
    ParameterEmitter &parameters_;
    ScopeEmitter &scopes_;
    StatementEmitter &statements_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
