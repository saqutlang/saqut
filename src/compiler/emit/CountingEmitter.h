// The reference-counting rules on single values (docs/heavyir-ownership.md part b): retain,
// release, temporary borrows with their epoch stamps and the hidden variables that keep values
// alive. Every mutation hook breaks exactly one rule on purpose (scripts/compiler_mutation.sh).
#pragma once

#include "compiler/emit/EmitterContext.h"

namespace saqut::compiler::emit {

class TypeEmitter;

class CountingEmitter {
  public:
    CountingEmitter(EmitterContext &context, TypeEmitter &types)
        : context_(context), builder_(context.builder), state_(context.state), types_(types) {}
    void retainValue(const Val &value);
    void releaseValue(const Val &value);
    hir::Var *stampOf(hir::Var *local);
    void clearStamp(hir::Var *local);
    void releaseIfOwned(const Val &value);
    Val retainIfFromContainer(Val value, int elementMutation, int fieldMutation); // rules 1, 2
    Val keepAsRead(Val value); // before a later operand whose block assigns
    Val spill(const Val &value);
    hir::Var *keepInVariable(const Val &value); // a new hidden $variable that holds it
    hir::Var *aliasOf(Ty type, hir::Value *value, const std::string &name);
    Val makeOwned(Val value);
    // K-109 temporary borrow rule: a retain that a release of the same function undoes takes an
    // epoch stamp.
    void storeSlotBorrow(hir::Var *slot, const Val &value);
    void storeRaw(hir::Var *slot, const Val &value);
    Val readSlot(hir::Var *slot, Ty type);

  private:
    hir::Var *newStamp();

    EmitterContext &context_;
    hir::Builder &builder_;
    FunctionState &state_;
    TypeEmitter &types_;
};

} // namespace saqut::compiler::emit
