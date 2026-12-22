// HIR generation: the two edges of a protected value (docs/ADR.md ADR-9/7; DECISIONS.md K-121/13).
// Inside a `lock` block a reference that is stored goes through `rt_mutex_enter`, and a string (or
// a value carrying strings) that is read into a place that keeps it goes through `rt_mutex_leave`.
// Both are emitted by the shape of the code; the runtime decides by the protected bit whether there
// is anything to do (src/runtime/lock_guard.cpp).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The reads that only look at the value: concatenation and comparison, `print`, `length`, the
// receiver of a string method and what a for-each walks. Every other read keeps the value.
void HirEmitter::collectReadOnly(const SyntaxNode &node) {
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
            if (typeOf(*callee.children[0]) == Ty::String)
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
HirEmitter::Val HirEmitter::leaveProtected(const SyntaxNode &node, Val value) {
    if (node.kind != NodeKind::Name && node.kind != NodeKind::Member &&
        node.kind != NodeKind::Index && node.kind != NodeKind::Call)
        return value;
    Ty type = concrete(value.type);
    if (value.value == nullptr || !isReferenceTy(type) || isMovableTy(type) || isHandleTy(type) ||
        state_.readOnly.count(&node) != 0 ||
        compilerMutation() == 220) // mutation 220: nothing is copied on the way out
        return value;
    hir::Type *longT = hirType(Ty::Long);
    if (isDirectSlot(type)) { // a string, or an opt of one
        hir::Value *bits = builder_.callRuntime(longT, "rt_mutex_leave",
                                                {builder_.refBits(hirType(type), value.value)});
        hir::Value *kept = builder_.bitsRef(hirType(type), bits);
        releaseIfOwned(value);
        return {kept, Own::Owned, value.type};
    }
    Val kept = fromSlot(type, ownSlot(value)); // such values are a few words
    kept.type = value.type;
    return kept;
}

// The slot of a value that goes to the other side of a protected value's edge: one reference, and
// for a value in a box a copy of everything in it, strings included. A `Result` is no reference of
// its own for the ownership analysis, so its Error may be held elsewhere as well.
hir::Value *HirEmitter::ownSlot(Val value) {
    Ty type = concrete(value.type);
    if (!isReferenceTy(type) || isDirectSlot(type))
        return toSlot(value);
    hir::Type *box = hirType(syntheticStruct({{"value", type}}));
    hir::Value *original = toSlot(value);
    hir::Value *copy = builder_.callRuntime(hirType(Ty::Long), "rt_deep_copy", {original});
    builder_.release(box, builder_.bitsRef(box, original));
    return copy;
}

// `value` is about to be stored into `container`. Returns what to store, owned by the caller.
HirEmitter::Val HirEmitter::enterProtected(const Val &container, Val value) {
    Ty type = concrete(value.type);
    if (value.value == nullptr || !isReferenceTy(type) || isHandleTy(type) ||
        compilerMutation() == 219) // mutation 219: what gets in is not marked
        return value;
    hir::Value *bits = ownSlot(value);
    bits = builder_.callRuntime(hirType(Ty::Long), "rt_mutex_enter",
                                {builder_.refBits(hirType(container.type), container.value), bits});
    Val entered = fromSlot(type, bits);
    entered.type = value.type;
    return entered;
}

} // namespace saqut::compiler
