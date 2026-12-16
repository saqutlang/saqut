// HIR generation: the reference-counting rules (issue #312, docs/heavyir-ownership.md part b).
// Strings are the only reference values of this milestone. Every mutation hook below breaks exactly
// one rule on purpose (scripts/compiler_mutation.sh); the sqt tests must notice each of them.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

void HirEmitter::retainValue(const Val &value) {
    if (value.type == Ty::String)
        builder_.retain(builder_.stringType(), value.value);
}

void HirEmitter::releaseValue(const Val &value) {
    if (value.type == Ty::String)
        builder_.release(builder_.stringType(), value.value);
}

void HirEmitter::releaseIfOwned(const Val &value) {
    if (value.own == Own::Owned)
        releaseValue(value);
}

// Rules 7, 8, 12: release the string locals of scopes[fromDepth..], innermost scope and latest
// declaration first. Only locals that were already declared are in the lists, so a not-yet-declared
// slot is never released.
void HirEmitter::releaseScopes(size_t fromDepth) {
    for (size_t i = scopes_.size(); i-- > fromDepth;) {
        auto &strings = scopes_[i].strings;
        for (size_t j = strings.size(); j-- > 0;)
            builder_.release(builder_.stringType(), strings[j]);
    }
}

// A %temporary dies at the end of its block. Before control flow splits (`&&`, `||`) a temporary that
// is still needed afterwards moves into a hidden $variable; ownership travels with it.
HirEmitter::Val HirEmitter::spill(const Val &value) {
    if (value.value == nullptr || value.value->vkind != hir::ValueKind::Inst)
        return value;
    hir::Var *slot = builder_.declareVariable(hirType(value.type), uniqueName("spill"),
                                              zeroValue(value.type));
    builder_.markVariableArtificial(slot);
    builder_.assignTo(builder_.copy(hirType(value.type), value.value), slot);
    return {slot, value.own, value.type};
}

// A hidden $variable holding a borrowed alias of `value` (the verifier only allows `copy` into a
// $variable). The alias carries no count of its own: it is released (or returned) exactly once.
hir::Var *HirEmitter::aliasOf(Ty type, hir::Value *value, const std::string &name) {
    hir::Var *alias = builder_.declareVariable(hirType(type), uniqueName(name), zeroValue(type));
    builder_.markVariableArtificial(alias);
    builder_.assignTo(builder_.copy(hirType(type), value), alias);
    return alias;
}

// Rule 6: a borrowed value must be retained before a variable keeps it. Rule 11: on assignment
// the order is "take the new value, store it, release the old one", so `x = x` stays correct.
// A declaration has no old value (the slot only holds the immortal placeholder).
void HirEmitter::storeIntoVariable(hir::Var *variable, Val value, bool isDeclaration) {
    hir::Type *type = hirType(value.type);
    if (value.type != Ty::String) {
        builder_.assignTo(builder_.copy(type, value.value), variable);
        return;
    }
    if (isDeclaration) {
        if (value.own == Own::Borrowed && compilerMutation() != 1) // mutation 1
            retainValue(value);
        builder_.assignTo(builder_.copy(type, value.value), variable);
        return;
    }
    if (compilerMutation() == 12) { // mutation 12: the old value is released before the new one is taken
        hir::Var *old = aliasOf(Ty::String, variable, "old");
        releaseValue({old, Own::Owned, Ty::String});
        if (value.own == Own::Borrowed)
            retainValue(value);
        builder_.assignTo(builder_.copy(type, value.value), variable);
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 2) // mutation 2
        retainValue(value);
    hir::Var *old = aliasOf(Ty::String, variable, "old"); // alias of the old value
    builder_.assignTo(builder_.copy(type, value.value), variable);
    auto copy = parameterCopies_.find(variable);
    if (compilerMutation() == 14 && copy != parameterCopies_.end()) { // mutation 14
        // the caller's borrowed argument is released instead of the copy's old value
        releaseValue({copy->second, Own::Owned, Ty::String});
        return;
    }
    if (compilerMutation() != 3) // mutation 3: the old value leaks
        releaseValue({old, Own::Owned, Ty::String});
}

// Parameters are borrowed (HANDOFF #39): the caller owns them and the callee never releases them.
// A parameter that the body assigns to gets an owned local copy at entry instead (retain, rule 6);
// every use and assignment goes to the copy, which then follows the ordinary local rules (7, 8, 11,
// 12). Releasing the old value on assignment is then safe: the entry retain separated the copy's
// count from the caller's. Parameters that are never assigned stay borrowed and cost nothing.
void HirEmitter::bindParameter(const FunctionInfo &info, size_t index, hir::Value *parameter) {
    Ty type = info.parameters[index];
    const std::string &name = info.parameterNames[index];
    if (!info.assignedParameters[index]) {
        scopes_.back().names[name] = {parameter, type};
        return;
    }
    hir::Var *copy = builder_.declareVariable(hirType(type), uniqueName(name), zeroValue(type));
    builder_.setVariableDebugName(copy, name);
    Val value{parameter, type == Ty::String ? Own::Borrowed : Own::Plain, type};
    if (compilerMutation() == 13) // mutation 13: the copy does not own its value
        value.own = Own::Owned;
    storeIntoVariable(copy, value, true);
    scopes_.back().names[name] = {copy, type};
    parameterCopies_[copy] = parameter;
    if (type == Ty::String && compilerMutation() != 15) // mutation 15: the copy is never released
        scopes_.back().strings.push_back(copy);
}

} // namespace saqut::compiler
