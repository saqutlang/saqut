// LockGuardEmitter: see LockGuardEmitter.h.
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/LockEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The reads that only look at the value: concatenation and comparison, `print`, `length`, the
// receiver of a string method and what a for-each walks. Every other read keeps the value.
void LockGuardEmitter::collectReadOnly(const SyntaxNode &node) {
    auto mark = [&](const SyntaxNode *read) {
        for (; read != nullptr; read = read->children[0]) {
            state_.readOnly.insert(read);
            if (read->kind != NodeKind::Paren)
                break;
        }
    };
    if (node.kind == NodeKind::Binary && node.text != "??") {
        mark(node.children[0]);
        mark(node.children[1]);
    } else if (node.kind == NodeKind::Assignment && node.text != "=") {
        mark(node.children[1]);
    } else if (node.kind == NodeKind::Member && program_.fieldIndices.count(&node) == 0 &&
               (node.text == "length" || node.text == "byteLength")) {
        mark(node.children[0]);
    } else if (node.kind == NodeKind::ForEachStatement ||
               node.kind == NodeKind::ForEachExpression) {
        mark(node.children[1]);
    } else if (node.kind == NodeKind::Call) {
        const SyntaxNode &callee = *node.children[0];
        auto target = program_.callTargets.find(&node);
        if (callee.kind == NodeKind::Member && program_.builtinMembers.count(&callee) != 0) {
            if (context_.typeOf(*callee.children[0]) == Ty::String)
                mark(callee.children[0]);
        } else if (target != program_.callTargets.end() && target->second->builtin) {
            for (size_t i = 1; i < node.children.size(); ++i)
                mark(node.children[i]);
        }
    }
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            collectReadOnly(*child);
}

// Strings, and the values that carry references in place (`Result`, a nested opt: they travel in a
// box), are copied on the way out. Structs and arrays cannot leave the block at all (the ownership
// analysis), and handles are counted atomically.
Val LockGuardEmitter::leaveProtected(const SyntaxNode &node, Val value) {
    if (node.kind != NodeKind::Name && node.kind != NodeKind::Member &&
        node.kind != NodeKind::Index && node.kind != NodeKind::Call)
        return value;
    Ty type = context_.concrete(value.type);
    if (value.value == nullptr || !isReferenceTy(type) || isMovableTy(type) || isHandleTy(type) ||
        state_.readOnly.count(&node) != 0 ||
        compilerMutation() == 220) // mutation 220: nothing is copied on the way out
        return value;
    hir::Type *longT = types_.hirType(Ty::Long);
    if (locks_.isDirectSlot(type)) { // a string, or an opt of one
        hir::Value *bits = builder_.callRuntime(
            longT, "rt_mutex_leave", {builder_.refBits(types_.hirType(type), value.value)});
        hir::Value *kept = builder_.bitsRef(types_.hirType(type), bits);
        counting_.releaseIfOwned(value);
        return {kept, Own::Owned, value.type};
    }
    Val kept = handles_.fromSlot(type, ownSlot(value)); // such values are a few words
    kept.type = value.type;
    return kept;
}

// The slot of a value that goes to the other side of a protected value's edge: one reference, and
// for a value in a box a copy of everything in it, strings included. A `Result` is no reference of
// its own for the ownership analysis, so its Error may be held elsewhere as well.
hir::Value *LockGuardEmitter::ownSlot(Val value) {
    Ty type = context_.concrete(value.type);
    if (!isReferenceTy(type) || locks_.isDirectSlot(type))
        return handles_.toSlot(value);
    hir::Type *box = types_.hirType(types_.syntheticStruct({{"value", type}}));
    hir::Value *original = handles_.toSlot(value);
    hir::Value *copy = builder_.callRuntime(types_.hirType(Ty::Long), "rt_deep_copy", {original});
    builder_.release(box, builder_.bitsRef(box, original));
    return copy;
}

// `value` is about to be stored into `container`. Returns what to store, owned by the caller.
Val LockGuardEmitter::enterProtected(const Val &container, Val value) {
    Ty type = context_.concrete(value.type);
    if (value.value == nullptr || !isReferenceTy(type) || isHandleTy(type) ||
        compilerMutation() == 219) // mutation 219: what gets in is not marked
        return value;
    hir::Value *bits = ownSlot(value);
    bits = builder_.callRuntime(
        types_.hirType(Ty::Long), "rt_mutex_enter",
        {builder_.refBits(types_.hirType(container.type), container.value), bits});
    Val entered = handles_.fromSlot(type, bits);
    entered.type = value.type;
    return entered;
}

} // namespace saqut::compiler::emit
