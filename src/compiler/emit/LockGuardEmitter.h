// The two edges of a protected value (docs/ADR.md ADR-9/7; DECISIONS.md K-121/13). Inside a
// `lock` block a reference that is stored goes through `rt_mutex_enter`, and a string (or a value
// carrying strings) that is read into a place that keeps it goes through `rt_mutex_leave`. Both are
// emitted by the shape of the code; the runtime decides by the protected bit whether there is
// anything to do (src/runtime/lock_guard.cpp).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class CountingEmitter;
class HandleEmitter;
class LockEmitter;
class TypeEmitter;

class LockGuardEmitter {
  public:
    LockGuardEmitter(EmitterContext &context, CountingEmitter &counting, HandleEmitter &handles,
                     LockEmitter &locks, TypeEmitter &types)
        : context_(context), program_(context.program), builder_(context.builder),
          state_(context.state), counting_(counting), handles_(handles), locks_(locks),
          types_(types) {}
    void collectReadOnly(const frontend::SyntaxNode &node);
    Val leaveProtected(const frontend::SyntaxNode &node, Val value);
    hir::Value *ownSlot(Val value); // the slot of a value that crosses that edge
    Val enterProtected(const Val &container, Val value);

  private:
    EmitterContext &context_;
    const TypedProgram &program_;
    hir::Builder &builder_;
    FunctionState &state_;
    CountingEmitter &counting_;
    HandleEmitter &handles_;
    LockEmitter &locks_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
