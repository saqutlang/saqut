// The call site of std panics: the std functions that can reach `__panic` (directly or through
// what they call) take three hidden trailing parameters, file (string), line and column of the
// user code that called them. A panic of std code then points at the caller, not at std/*.sqt.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ExternEmitter;
class ReachabilityAnalysis;
class TypeEmitter;

class CallSiteEmitter {
  public:
    CallSiteEmitter(EmitterContext &context, ExternEmitter &externs,
                    ReachabilityAnalysis &reachability, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), externs_(externs), reachability_(reachability), types_(types) {}
    bool needsSite(const FunctionInfo &info) const { return siteFunctions_.count(&info) != 0; }
    void markSiteFunctions();
    void addSiteParameters(const FunctionInfo &info, std::vector<hir::Type *> &parameters,
                           std::vector<std::string> &names);
    std::vector<hir::Value *> siteArguments(const frontend::SyntaxNode &at);
    void emitPanic(const frontend::SyntaxNode &at, int code, bool atCaller = false);

  private:
    bool callsPanic(const FunctionInfo &info) const;
    // True when a subclass of the method's class puts it into an interface table.
    bool inInterfaceTable(const FunctionInfo &info) const;

    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    ExternEmitter &externs_;
    ReachabilityAnalysis &reachability_;
    TypeEmitter &types_;
    std::unordered_set<const FunctionInfo *> siteFunctions_; // the std functions that take it
};

} // namespace saqut::compiler::emit
