// ParameterEmitter: see ParameterEmitter.h.
#include "compiler/emit/ParameterEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// Parameters are borrowed (DECISIONS.md K-39): the caller owns them and the callee never releases
// them. A parameter that the body assigns to gets an owned local copy at entry instead (retain,
// rule 6); every use and assignment goes to the copy, which then follows the ordinary local rules
// (7, 8, 11, 12). Releasing the old value on assignment is then safe: the entry retain separated
// the copy's count from the caller's. Parameters that are never assigned stay borrowed and cost
// nothing.
void ParameterEmitter::bindParameter(const FunctionInfo &info, size_t index,
                                     hir::Value *parameter) {
    Ty type = context_.concrete(info.parameters[index]);
    const std::string &name = info.parameterNames[index];
    // the parameter of a callback arrives with a reference of its own (K-125/4)
    bool received = info.isCallback && isReferenceTy(type);
    if (program_.boxedDeclarations.count(info.node->children[1]->children[index]) != 0) {
        Own own = received ? Own::Owned : isReferenceTy(type) ? Own::Borrowed : Own::Plain;
        state_.scopes.back().names[name] = cells_.makeCell(type, {parameter, own, type}, name);
        return;
    }
    if (static_cast<hir::Param *>(parameter)->owned) {
        bindOwnedParameter(info, index, static_cast<hir::Param *>(parameter));
        return;
    }
    if (received) {
        hir::Var *local = locals_.declareLocal(type, name);
        builder_.setVariableDebugName(local, name);
        locals_.storeIntoVariable(local, {parameter, Own::Owned, type}, true);
        state_.scopes.back().names[name] = {local, type};
        locals_.keepReference(local, type, substitute(info.parameters[index], state_.bindings));
        return;
    }
    if (!info.assignedParameters[index] && !info.capturedParameters[index]) {
        state_.scopes.back().names[name] = {parameter, type};
        return;
    }
    hir::Var *copy = locals_.declareLocal(type, name);
    builder_.setVariableDebugName(copy, name);
    Val value{parameter, isReferenceTy(type) ? Own::Borrowed : Own::Plain, type};
    if (compilerMutation() == 13) // mutation 13: the copy does not own its value
        value.own = Own::Owned;
    locals_.storeIntoVariable(copy, value, true);
    state_.scopes.back().names[name] = {copy, type};
    state_.parameterCopies[copy] = parameter;
    if (compilerMutation() != 15) // mutation 15: the copy is never released
        locals_.keepReference(copy, type, substitute(info.parameters[index], state_.bindings));
}

// The callee side. A directly moved parameter is read once by its one use (readBinding hands out
// the +1); otherwise the parameter moves into a local at entry, which the scope releases like any
// owned local (the store of `this.f = p` then retains, as for every borrowed read).
void ParameterEmitter::bindOwnedParameter(const FunctionInfo &info, size_t index,
                                          hir::Param *parameter) {
    Ty type = context_.concrete(info.parameters[index]);
    const std::string &name = info.parameterNames[index];
    if (index < state_.constructorOwned.size() && state_.constructorOwned[index].direct) {
        state_.movableParameters[parameter] = {type, false};
        state_.scopes.back().names[name] = {parameter, type};
        return;
    }
    hir::Var *copy = locals_.declareLocal(type, name);
    builder_.setVariableDebugName(copy, name);
    locals_.storeIntoVariable(copy, {parameter, Own::Owned, type}, true);
    state_.scopes.back().names[name] = {copy, type};
    if (compilerMutation() != 167) // mutation 167: the owned parameter is never released (leak)
        locals_.keepReference(copy, type, substitute(info.parameters[index], state_.bindings));
}

// A directly moved parameter whose use never ran (the checker's name resolution found another
// binding there, or the constructor ends first) still owns its +1: release it.
void ParameterEmitter::releaseUnmovedParameters() {
    for (auto &entry : state_.movableParameters)
        if (!entry.second.moved && compilerMutation() != 167)
            counting_.releaseValue({entry.first, Own::Owned, entry.second.type});
}

// After the init call: an argument at a borrowed position is released like any call argument; one
// at an owned position was handed over (K-111). Mutation 166 releases it anyway (a double release).
void ParameterEmitter::releaseArgumentsAfterInit(const hir::Function *init,
                                                 const std::vector<Val> &arguments) {
    for (size_t i = 0; i < arguments.size(); ++i)
        if (!init->params[i]->owned || compilerMutation() == 166)
            counting_.releaseIfOwned(arguments[i]);
}

} // namespace saqut::compiler::emit
