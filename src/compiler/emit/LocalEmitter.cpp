// LocalEmitter: see LocalEmitter.h.
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// A $variable for a local of `type`; an array/struct local gets an opt<T> slot (see HirEmitter.h).
hir::Var *LocalEmitter::declareLocal(Ty type, const std::string &name) {
    Ty slot = slotTypeOf(type);
    hir::Var *variable = builder_.declareVariable(types_.hirType(slot), context_.uniqueName(name),
                                                  types_.zeroValue(slot));
    if (isBoxed(type))
        state_.boxed.insert(variable);
    return variable;
}

// Rule 6: a borrowed value must be retained before a variable keeps it. Rule 11: on assignment
// the order is "take the new value, store it, release the old one", so `x = x` stays correct.
// A declaration has no old value (the slot only holds the immortal placeholder or null).
void LocalEmitter::storeIntoVariable(hir::Var *variable, Val value, bool isDeclaration) {
    bool boxed = state_.boxed.count(variable) != 0;
    Ty slot = boxed ? Ty::optionalOf(value.type) : value.type;
    auto write = [&]() {
        if (boxed)
            builder_.assignTo(builder_.optSome(types_.hirType(value.type), value.value), variable);
        else
            builder_.assignTo(builder_.copy(types_.hirType(slot), value.value), variable);
    };
    if (!isReferenceTy(value.type)) {
        write();
        return;
    }
    // K-109: a retain of a borrowed value is a temporary borrow; the local's release takes its
    // epoch stamp
    auto retainForLocal = [&]() {
        builder_.retain(types_.hirType(value.type), value.value, counting_.stampOf(variable));
    };
    // an owned value that is itself a stamped temporary borrow (`let l : T = x else {...}`) passes
    // its stamp on
    auto adoptStamp = [&]() {
        hir::Type *longType = types_.hirType(Ty::Long);
        builder_.assignTo(builder_.copy(longType, value.stamp), counting_.stampOf(variable));
    };
    if (isDeclaration) {
        if (value.own == Own::Borrowed && compilerMutation() != 1) // mutation 1
            retainForLocal();
        else if (value.own == Own::Owned && value.stamp != nullptr)
            adoptStamp();
        write();
        return;
    }
    if (compilerMutation() ==
        12) { // mutation 12: the old value is released before the new one is taken
        hir::Var *old = counting_.aliasOf(slot, variable, "old");
        counting_.releaseValue({old, Own::Owned, slot});
        if (value.own == Own::Borrowed)
            counting_.retainValue(value);
        write();
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 2) // mutation 2
        retainForLocal();
    else if (value.own == Own::Owned && value.stamp != nullptr)
        adoptStamp();
    else if (compilerMutation() != 165) // mutation 165: an owned value keeps the old stamp
        counting_.clearStamp(variable);
    hir::Var *old = counting_.aliasOf(slot, variable, "old"); // alias of the old value
    write();
    auto copy = state_.parameterCopies.find(variable);
    if (compilerMutation() == 14 && copy != state_.parameterCopies.end()) { // mutation 14
        // the caller's borrowed argument is released instead of the copy's old value
        counting_.releaseValue({copy->second, Own::Owned, value.type});
        return;
    }
    if (compilerMutation() != 3) // mutation 3: the old value leaks
        counting_.releaseValue({old, Own::Owned, slot});
}

bool LocalEmitter::outlivesSweep(Ty declared) {
    if (declared.is(TyKind::Optional))
        return outlivesSweep(declared.element());
    if (compilerMutation() == 236) // mutation 236: `shared` locals are not listed
        return isHandleTy(declared);
    return isHandleTy(declared) || declared.isShared();
}

Ty LocalEmitter::declaredType(const frontend::SyntaxNode &node) const {
    return substitute(program_.types.at(&node), state_.bindings);
}

void LocalEmitter::keepReference(hir::Var *variable, Ty type, Ty declared) {
    if (!isReferenceTy(type))
        return;
    state_.scopes.back().references.push_back({variable, slotTypeOf(type)});
    if (!state_.lockSetup && outlivesSweep(declared == Ty::Error ? type : declared))
        roots_.keep(variable);
}

} // namespace saqut::compiler::emit
