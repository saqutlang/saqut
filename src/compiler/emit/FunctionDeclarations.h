// The HIR function of every function, method, generic instance and init function, and the
// queue of bodies still to emit.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CallSiteEmitter;
class OwnedParameterAnalysis;
class ReachabilityAnalysis;
class TypeEmitter;

class FunctionDeclarations {
  public:
    FunctionDeclarations(EmitterContext &context, CallSiteEmitter &callSites,
                         OwnedParameterAnalysis &ownedAnalysis, ReachabilityAnalysis &reachability,
                         TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          counter_(context.counter), callSites_(callSites), ownedAnalysis_(ownedAnalysis),
          reachability_(reachability), types_(types) {}
    void enqueue(PendingBody body) { pending_.push_back(std::move(body)); }
    // By index: emitting a body queues more of them.
    size_t pendingCount() const { return pending_.size(); }
    PendingBody pendingBody(size_t index) const { return pending_[index]; }
    hir::Function *functionOf(const FunctionInfo *info) const { return hirFunctions_.at(info); }
    bool isDeclared(const FunctionInfo *info) const { return hirFunctions_.count(info) != 0; }
    void define(const FunctionInfo &info, hir::Function *function) {
        hirFunctions_[&info] = function;
    }
    void declareFunctions();
    void declareOne(FunctionInfo &info);
    hir::Function *standardFunction(const std::string &name);
    // the hidden call site parameters of a std method that needs them
    void addSiteParameters(const FunctionInfo &info, std::vector<hir::Type *> &parameters,
                           std::vector<std::string> &names);
    hir::Function *functionInstance(FunctionInfo &info, const std::vector<Ty> &arguments);
    hir::Function *methodFunction(FunctionInfo &method, Ty classType);
    hir::Function *classInit(Ty classType);

    TypeBindings callBindings(const frontend::SyntaxNode &call, const FunctionInfo &target) const;

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    unsigned &counter_;
    CallSiteEmitter &callSites_;
    OwnedParameterAnalysis &ownedAnalysis_;
    ReachabilityAnalysis &reachability_;
    TypeEmitter &types_;
    std::unordered_map<const FunctionInfo *, hir::Function *> hirFunctions_;
    std::map<InstanceKey, hir::Function *> instances_; // generic functions and methods
    std::unordered_map<Ty, hir::Function *> classInits_;
    std::vector<PendingBody> pending_; // bodies still to emit, in order
};

} // namespace saqut::compiler::emit
