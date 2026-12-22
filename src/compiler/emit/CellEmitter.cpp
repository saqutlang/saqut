// CellEmitter: see CellEmitter.h.
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The cell takes a reference of its own; the variable that holds the cell is released by the scope.
// Its field has the type of a local's slot, so a late `let` starts empty there too.
Binding CellEmitter::makeCell(Ty type, const Val &value, const std::string &name) {
    Ty cell = types_.syntheticStruct({{"value", slotTypeOf(type)}});
    hir::Value *stored = nullptr;
    if (value.value == nullptr) { // declared without a value
        stored = types_.zeroValue(slotTypeOf(type));
    } else {
        if (isReferenceTy(type) && value.own != Own::Owned)
            counting_.retainValue(value);
        stored = isBoxed(type) ? builder_.optSome(types_.hirType(type), value.value) : value.value;
    }
    hir::Type *cellT = types_.hirType(cell);
    hir::Value *object = builder_.objNew(cellT, {{0, stored}});
    hir::Var *variable = locals_.declareLocal(cell, name);
    locals_.storeIntoVariable(variable, {object, Own::Owned, cell}, true);
    locals_.keepReference(variable, cell);
    return {variable, type, -1, true};
}

// A for-each variable a callback captures: a cell of its own in every round.
void CellEmitter::boxLoopVariable(const SyntaxNode &loop, Ty element) {
    if (program_.boxedDeclarations.count(&loop) == 0)
        return;
    std::string name(loop.text);
    Val current = scopes_.readBinding(*scopes_.findBinding(name));
    state_.scopes.back().names[name] = makeCell(element, current, name);
}

// The cell object itself: held by a variable, or reached through a lambda's environment.
hir::Value *CellEmitter::cellObject(const Binding &binding) {
    Ty cell = types_.syntheticStruct({{"value", slotTypeOf(binding.type)}});
    if (binding.capture >= 0) {
        hir::Value *held = builder_.refLoad(types_.hirType(slotTypeOf(cell)),
                                            lambdas_.captureField(binding.capture));
        return builder_.optUnwrap(types_.hirType(cell), held);
    }
    return scopes_.readBinding({binding.value, cell}).value;
}

// The value is retained: a callback may replace it while an expression still uses it (the thread is
// idle inside a `receive` in the middle of that expression).
Val CellEmitter::readCell(const Binding &binding) {
    Ty cell = types_.syntheticStruct({{"value", slotTypeOf(binding.type)}});
    hir::Value *value = builder_.fieldGet(types_.hirType(cell), cellObject(binding), 0);
    if (isBoxed(binding.type))
        value = builder_.optUnwrap(types_.hirType(binding.type), value);
    if (!isReferenceTy(binding.type))
        return {value, Own::Plain, binding.type};
    counting_.retainValue({value, Own::Borrowed, binding.type});
    return {value, Own::Owned, binding.type};
}

void CellEmitter::storeIntoCell(const Binding &binding, Val value) {
    Ty slot = slotTypeOf(binding.type);
    Ty cell = types_.syntheticStruct({{"value", slot}});
    if (isReferenceTy(binding.type) && value.own != Own::Owned)
        counting_.retainValue(value);
    hir::Value *stored = value.value;
    if (isBoxed(binding.type))
        stored = builder_.optSome(types_.hirType(binding.type), value.value);
    hir::Value *object = cellObject(binding);
    hir::Type *cellT = types_.hirType(cell);
    if (!isReferenceTy(binding.type)) {
        builder_.fieldSet(cellT, object, 0, stored);
        return;
    }
    hir::Instruction *old = builder_.fieldGet(cellT, object, 0);
    builder_.fieldSet(cellT, object, 0, stored);
    counting_.releaseValue({old, Own::Owned, slot});
}

// A moved variable that lives in a cell: the cell lets go before the uniqueness check, the value
// read from it keeps the one reference.
void CellEmitter::emptyCell(const Binding &binding) {
    Ty slot = slotTypeOf(binding.type);
    Ty cell = types_.syntheticStruct({{"value", slot}});
    hir::Value *object = cellObject(binding);
    hir::Type *cellT = types_.hirType(cell);
    hir::Instruction *old = builder_.fieldGet(cellT, object, 0);
    builder_.fieldSet(cellT, object, 0, types_.zeroValue(slot));
    counting_.releaseValue({old, Own::Owned, slot});
}

hir::Value *CellEmitter::thisValue(Ty type) {
    return state_.selfSlot != nullptr ? builder_.optUnwrap(types_.hirType(type), state_.selfSlot)
                                      : state_.self;
}

} // namespace saqut::compiler::emit
