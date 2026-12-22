#include "heavyir/LowerValues.h"

namespace saqut::hir::lowering {

L::Value *ValueBindings::val(const Value *v) {
    if (v->isConstant())
        return literals_.constant(v);
    if (v->vkind == ValueKind::Var) {
        auto *var = static_cast<const Var *>(v);
        if (auto it = slots_.find(var); it != slots_.end())
            return b_.load(layout_.ty(var->type), it->second);
        return vars_.at(var);
    }
    return vmap_.at(v);
}
// Writing a $variable: straight into it, or through its slot when its address is taken
void ValueBindings::writeVar(const Var *var, L::Value *v) {
    if (auto it = slots_.find(var); it != slots_.end()) {
        b_.store(v, it->second);
        return;
    }
    store(vars_.at(var), v);
}

// Bind the result of a HeavyIR instruction
// If v was just produced and is bound nowhere, write the result straight into the $variable,
// otherwise copy
void ValueBindings::store(L::Variable *var, L::Value *v) {
    if (v->vkind == L::ValueKind::Instruction && !mapped_.count(v))
        b_.assign(var, v);
    else
        b_.copyTo(var, v);
}
void ValueBindings::define(const Instruction &I, L::Value *v) {
    if (I.dest) {
        writeVar(I.dest, v);
        return;
    }
    if (auto it = initOf_.find(&I); it != initOf_.end()) {
        writeVar(it->second, v);
        return;
    }
    if (spilled_.count(&I)) {
        auto *var = b_.var(v->type, I.name.empty() ? "s" + std::to_string(++flow_.current().carryN)
                                                   : I.name);
        if (opts_.debug)
            var->dbgArtificial = true; // a %temporary carrier: not a source variable
        store(var, v);
        vmap_[&I] = var;
        return;
    }
    if (v->vkind == L::ValueKind::Instruction && v->name.empty() && !I.name.empty())
        v->name = I.name;
    vmap_[&I] = v;
    mapped_.insert(v);
}

void ValueBindings::reset() {
    vmap_.clear();
    mapped_.clear();
    vars_.clear();
    slots_.clear();
    spilled_.clear();
    initOf_.clear();
}

} // namespace saqut::hir::lowering
