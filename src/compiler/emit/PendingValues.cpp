// PendingValues: see PendingValues.h.
#include "compiler/emit/PendingValues.h"
#include "compiler/emit/CountingEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool mayLeaveEarly(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Lambda:
    case NodeKind::Defer:
        return false; // its body runs later and leaves only itself
    case NodeKind::Propagate:
        return true;
    case NodeKind::Return:
    case NodeKind::Break:
    case NodeKind::Continue:
    case NodeKind::Yield:
        // mutation 886: only `x?` is seen as a way out
        return compilerMutation() != 886;
    default:
        break;
    }
    for (const SyntaxNode *child : node.children) {
        // mutation 889: a way out below a call is not seen
        if (compilerMutation() == 889 && child->kind == NodeKind::Call)
            continue;
        if (mayLeaveEarly(*child))
            return true;
    }
    return false;
}

void PendingValues::hold(const Val &value) {
    if (value.own != Own::Owned || value.value == nullptr || !isReferenceTy(value.type) ||
        state_.scopes.empty() || compilerMutation() == 885) // mutation 885: nothing is held
        return;
    for (const Entry &entry : entries_)
        if (entry.value == value.value)
            return;
    hir::Var *variable = value.value->vkind == hir::ValueKind::Var
                             ? static_cast<hir::Var *>(value.value)
                             : counting_.keepInVariable(value); // a retained or owned %parameter
    Ty slot = state_.boxed.count(variable) != 0 ? Ty::optionalOf(value.type) : value.type;
    if (value.stamp != nullptr) // K-109: a temporary borrow is released under its stamp
        state_.localStamps[variable] = value.stamp;
    state_.scopes.back().references.push_back({variable, slot});
    entries_.push_back({value.value, variable, state_.scopes.size() - 1});
}

PendingValues::~PendingValues() {
    if (compilerMutation() == 887) // mutation 887: a consumed value stays listed (double release)
        return;
    for (const Entry &entry : entries_) {
        auto &references = state_.scopes[entry.scope].references;
        for (size_t i = references.size(); i-- > 0;)
            if (references[i].variable == entry.variable) {
                references.erase(references.begin() + static_cast<long>(i));
                break;
            }
        state_.localStamps.erase(entry.variable);
    }
}

} // namespace saqut::compiler::emit
