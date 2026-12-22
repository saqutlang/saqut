// Which LightIR value or $variable stands for each HeavyIR value of the function being lowered.
#pragma once

#include "heavyir/LowerFlow.h"
#include <unordered_set>

namespace saqut::hir::lowering {

class ValueBindings {
  public:
    ValueBindings(const LowerContext &context, TypeLayout &layout, LiteralPool &literals,
                  BlockFlow &flow)
        : opts_(context.options), b_(context.builder), layout_(layout), literals_(literals),
          flow_(flow) {}

    void reset();
    void bindParameter(const Value *parameter, L::Value *argument) { vmap_[parameter] = argument; }
    void bindVariable(const Var *var, L::Variable *variable) { vars_[var] = variable; }
    L::Variable *variable(const Var *var) const { return vars_.at(var); }
    // an address-taken $variable: `address` holds the address of its frame slot
    void bindSlot(const Var *var, L::Variable *address) { slots_[var] = address; }
    L::Variable *slotAddress(const Var *var) const { return slots_.at(var); }
    void bindInitializer(const Instruction *I, const Var *var) { initOf_[I] = var; }
    // %temporaries that must be moved into a $variable (see collectSpills)
    std::unordered_set<const Instruction *> &spilled() { return spilled_; }
    // does the HeavyIR instruction's result go anywhere
    bool isUsed(const Instruction &I) const {
        return I.dest || !I.name.empty() || initOf_.count(&I);
    }

    L::Value *val(const Value *v);
    // Writing a $variable: straight into it, or through its slot when its address is taken
    void writeVar(const Var *var, L::Value *v);
    // Bind the result of a HeavyIR instruction
    void define(const Instruction &I, L::Value *v);

  private:
    // If v was just produced and is bound nowhere, write the result straight into the $variable,
    // otherwise copy
    void store(L::Variable *var, L::Value *v);

    const LowerOptions &opts_;
    L::Builder &b_;
    TypeLayout &layout_;
    LiteralPool &literals_;
    BlockFlow &flow_;
    std::unordered_map<const Value *, L::Value *> vmap_; // %param, %temporary (not split)
    std::unordered_set<const L::Value *> mapped_;        // LightIR values bound to a HeavyIR value
    std::unordered_map<const Var *, L::Variable *> vars_;
    // $variables whose address is taken (var_ref): they live in a frame slot; the LightIR $variable
    // holds the slot's address and every read/write goes through load/store
    std::unordered_map<const Var *, L::Variable *> slots_;
    std::unordered_set<const Instruction *> spilled_;
    std::unordered_map<const Instruction *, const Var *>
        initOf_; // $variable initial instruction -> variable
};

} // namespace saqut::hir::lowering
