// `ch.onMessage(void(v : T) { ... })` (DECISIONS.md K-120/2, 11, K-121/7). The captured locals of
// the registering function live in heap cells. The lambda body is a function `(box, value)`; a loop
// on a callback thread receives from the channel and calls it. The runtime runs that thread only
// while the registering thread is idle (runtime/callback.cpp).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CellEmitter;
class CountingEmitter;
class ExpressionEmitter;
class FlowEmitter;
class FunctionDeclarations;
class LocalEmitter;
class OptionalEmitter;
class ScopeEmitter;
class TypeEmitter;

class CallbackEmitter {
  public:
    CallbackEmitter(EmitterContext &context, CellEmitter &cells, CountingEmitter &counting,
                    ExpressionEmitter &expressions, FlowEmitter &flow,
                    FunctionDeclarations &functions, LocalEmitter &locals,
                    OptionalEmitter &optionals, ScopeEmitter &scopes, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), counter_(context.counter), roots_(context.roots), cells_(cells),
          counting_(counting), expressions_(expressions), flow_(flow), functions_(functions),
          locals_(locals), optionals_(optionals), scopes_(scopes), types_(types) {}
    void emitCallback(const frontend::SyntaxNode &node);
    void bindCallbackCaptures(const FunctionInfo &info, Ty box, hir::Value *environment);
    void emitCallbackLoops();

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    unsigned &counter_;
    PanicRoots &roots_;
    CellEmitter &cells_;
    CountingEmitter &counting_;
    ExpressionEmitter &expressions_;
    FlowEmitter &flow_;
    FunctionDeclarations &functions_;
    LocalEmitter &locals_;
    OptionalEmitter &optionals_;
    ScopeEmitter &scopes_;
    TypeEmitter &types_;
    struct CallbackLoop {
        hir::Function *function = nullptr; // (i64 box) -> void
        hir::Function *body = nullptr;     // (box, value) -> void
        hir::Function *receive = nullptr;
        Ty box;
        Ty channel;
        TypeBindings bindings;
    };
    std::vector<CallbackLoop> callbackLoops_;
};

} // namespace saqut::compiler::emit
