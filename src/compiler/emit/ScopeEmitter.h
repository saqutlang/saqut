// Name lookup and the ends of scopes: whoever leaves a scope releases the reference locals
// declared in it (rules 7, 8, 12).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CellEmitter;
class LambdaEmitter;
class LockEmitter;
class TypeEmitter;

class ScopeEmitter {
  public:
    ScopeEmitter(EmitterContext &context, CellEmitter &cells, LambdaEmitter &lambdas,
                 LockEmitter &locks, TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state), cells_(cells),
          lambdas_(lambdas), locks_(locks), types_(types) {}
    const Binding *findBinding(const std::string &name) const;
    Val readBinding(const Binding &binding);
    void popScope(); // releases the scope's string locals when control can still reach its end
    // leaves scopes[fromDepth..]: their `defer`s run, then their reference locals are released
    void releaseScopes(size_t fromDepth);
    bool hasDeferred(size_t fromDepth) const;

    void pushScope() { context_.state.scopes.emplace_back(); }

  private:
    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    CellEmitter &cells_;
    LambdaEmitter &lambdas_;
    LockEmitter &locks_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
