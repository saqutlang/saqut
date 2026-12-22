// Which functions of the program can run at all.
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class ReachabilityAnalysis {
  public:
    explicit ReachabilityAnalysis(EmitterContext &context)
        : context_(context), program_(context.program) {}
    std::unordered_set<const void *> reachableFunctions() const;
    bool isFunction(const void *target) const;

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    mutable std::unordered_set<const void *> functionSet_;
};

} // namespace saqut::compiler::emit
