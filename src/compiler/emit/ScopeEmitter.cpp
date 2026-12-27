// ScopeEmitter: see ScopeEmitter.h.
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LockEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// Innermost declaration first: a shadowing local hides the outer one (#332).
const Binding *ScopeEmitter::findBinding(const std::string &name) const {
    if (compilerMutation() == 17) { // mutation 17: the outermost declaration wins
        for (const Scope &scope : state_.scopes) {
            auto found = scope.names.find(name);
            if (found != scope.names.end())
                return &found->second;
        }
        return nullptr;
    }
    for (auto it = state_.scopes.rbegin(); it != state_.scopes.rend(); ++it) {
        auto found = it->names.find(name);
        if (found != it->names.end())
            return &found->second;
    }
    return nullptr;
}

// Reading a name: a %parameter or an unboxed $variable is used directly, a boxed one is unwrapped
// (the slot is never null once the name is in scope).
Val ScopeEmitter::readBinding(const Binding &binding) {
    if (binding.cell) // also a captured one: the capture is the variable that holds the cell
        return cells_.readCell(binding);
    if (binding.capture >= 0)
        return lambdas_.readCapture(binding);
    Own own = isReferenceTy(binding.type) ? Own::Borrowed : Own::Plain;
    // K-111: the one use of a directly moved owned parameter takes its +1
    auto movable = state_.movableParameters.find(binding.value);
    if (movable != state_.movableParameters.end() && !movable->second.moved &&
        own == Own::Borrowed) {
        if (compilerMutation() !=
            169) // mutation 169: the move is not recorded (the parameter is released again)
            movable->second.moved = true;
        return {binding.value, Own::Owned, binding.type};
    }
    auto *variable = binding.value->vkind == hir::ValueKind::Var
                         ? static_cast<hir::Var *>(binding.value)
                         : nullptr;
    if (variable != nullptr && state_.boxed.count(variable) != 0)
        return {builder_.optUnwrap(types_.hirType(binding.type), variable), own, binding.type};
    return {binding.value, own, binding.type};
}

// Rule 7: the end of a scope releases its string locals, unless control already left through a
// return/break/continue (those released them on their own way out).
void ScopeEmitter::popScope() {
    if (!state_.terminated && compilerMutation() != 4) // mutation 4: scope end releases nothing
        releaseScopes(state_.scopes.size() - 1);
    state_.scopes.pop_back();
}

bool ScopeEmitter::hasDeferred(size_t fromDepth) const {
    for (size_t i = fromDepth; i < state_.scopes.size(); ++i)
        if (!state_.scopes[i].deferred.empty())
            return true;
    return false;
}

// Rules 7, 8, 12: release the reference locals of scopes[fromDepth..], innermost scope and latest
// declaration first. Only locals that were already declared are in the lists, so a not-yet-declared
// slot is never released.
void ScopeEmitter::releaseScopes(size_t fromDepth) {
    for (size_t i = state_.scopes.size(); i-- > fromDepth;) {
        // a `lock` scope: its values are released while the lock is held; the mutex itself, when
        // the block holds a reference of it (the first of the scope), after the unlock
        const Scope &scope = state_.scopes[i];
        // latest first; before the locals go (mutation 1336: in the order written)
        for (size_t k = scope.deferred.size(); k-- > 0;) {
            size_t at = compilerMutation() == 1336 ? scope.deferred.size() - 1 - k : k;
            lambdas_.runDeferred(scope.deferred[at]);
        }
        hir::Value *next = locks_.unlockValue(scope);
        const auto &references = scope.references;
        size_t after = next != nullptr && scope.unlock.ownsMutex ? 1 : 0;
        auto release = [&](const Local &local) {
            auto stamp = state_.localStamps.find(local.variable);
            builder_.release(types_.hirType(local.slotType), local.variable,
                             stamp == state_.localStamps.end() ? nullptr : stamp->second);
        };
        for (size_t j = references.size(); j-- > after;)
            release(references[j]);
        if (next != nullptr)
            builder_.callRuntime(
                builder_.voidType(), "rt_mutex_unlock",
                {builder_.refBits(types_.hirType(scope.unlock.type),
                                  readBinding({scope.unlock.mutex, scope.unlock.type}).value),
                 next});
        if (after == 1)
            release(references[0]);
    }
}

} // namespace saqut::compiler::emit
