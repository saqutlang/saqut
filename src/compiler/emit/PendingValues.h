// The owned values that wait while a later operand is evaluated. When that operand can leave the
// function, loop or block, they are listed in the innermost scope, so the exit releases them
// (docs/heavyir-ownership.md, part b).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountingEmitter;

// `?`, `return`, `break`, `continue` or `yield` anywhere inside, lambda bodies excepted.
bool mayLeaveEarly(const frontend::SyntaxNode &node);

// What one operand list holds back; the values are taken off the list when it ends.
class PendingValues {
  public:
    PendingValues(FunctionState &state, CountingEmitter &counting)
        : state_(state), counting_(counting) {}
    ~PendingValues();
    PendingValues(const PendingValues &) = delete;
    PendingValues &operator=(const PendingValues &) = delete;
    // Before an operand that can leave. Does nothing for a value that is not owned or already held.
    void hold(const Val &value);

  private:
    struct Entry {
        hir::Value *value = nullptr;  // what was asked to be held
        hir::Var *variable = nullptr; // the listed $variable that holds it
        size_t scope = 0;
    };

    FunctionState &state_;
    CountingEmitter &counting_;
    std::vector<Entry> entries_;
};

} // namespace saqut::compiler::emit
