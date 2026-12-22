// TransferEmitter: see TransferEmitter.h.
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val TransferEmitter::emitCopy(const SyntaxNode &node) {
    Val value = expressions_.emitExpression(*node.children[0]);
    Ty type = context_.concrete(value.type);
    if (!isMovableTy(type) ||
        compilerMutation() == 199) // mutation 199: `copy` hands over the original
        return value;
    context_.locate(node);
    hir::Type *reference = types_.hirType(type);
    hir::Value *bits = builder_.refBits(reference, value.value);
    // the argument of `send` or `spawn` is marked while it is copied: no second walk
    const char *copier =
        program_.crossingCopies.count(&node) != 0 ? "rt_deep_copy_crossing" : "rt_deep_copy";
    hir::Value *copied = builder_.callRuntime(types_.hirType(Ty::Long), copier, {bits});
    hir::Value *result = builder_.bitsRef(reference, copied);
    counting_.releaseIfOwned(value);
    return {result, Own::Owned, value.type};
}

void TransferEmitter::markShareable(hir::Type *type, int depth) {
    if (compilerMutation() == 215 && depth > 1) // mutation 215: the closure stops early
        return;
    if (type->isOpt()) {
        markShareable(type->elem, depth);
    } else if (type->isArray()) {
        if (builder_.markShareable(type))
            markShareable(type->elem, depth + 1);
    } else if (type->isObj() || type->isStruct()) {
        if (type->def->atomicRc || (type->isObj() && !builder_.markShareable(type)))
            return;
        for (const hir::Field &field : type->def->fields)
            markShareable(field.type, depth + 1);
    }
}

// For a move the check is the sender's last touch of the graph, after its local is emptied: it
// takes the objects out of the sender's cycle candidates, and a later release would register the
// root again, for a collection that runs when the receiver has long freed it. `share` leaves the
// sender a reference, so there the check comes before the receiver's is taken.
void TransferEmitter::emitTransferCheck(const SyntaxNode &argument, const Val &value) {
    if (program_.transfers.count(&argument) == 0 || !isMovableTy(context_.concrete(value.type)))
        return;
    if (compilerMutation() ==
        200) // mutation 200: a moved value is not checked for other references
        return;
    frontend::LineColumn position = context_.fileOf(argument).lineColumn(argument.span.begin);
    hir::Type *intT = types_.hirType(Ty::Int);
    hir::Value *bits = builder_.refBits(types_.hirType(value.type), value.value);
    if (program_.transfers.at(&argument) == Transfer::Share)
        markShareable(types_.hirType(value.type));
    const char *check = program_.transfers.at(&argument) == Transfer::Share ? "rt_share_freeze"
                                                                            : "rt_transfer_check";
    builder_.callRuntime(builder_.voidType(), check,
                         {bits, builder_.stringConst(context_.fileOf(argument).name()),
                          builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                          builder_.constSigned(intT, static_cast<int64_t>(position.column))});
}

bool TransferEmitter::isShareTransfer(const SyntaxNode &argument) const {
    auto transfer = program_.transfers.find(&argument);
    return transfer != program_.transfers.end() &&
           (transfer->second == Transfer::Share ||
            compilerMutation() == 228); // mutation 228: a move too is checked before the release
}

// After a move the sender's slot holds null: it gives up its reference, and the scope end releases
// nothing.
void TransferEmitter::emptyMovedLocal(const SyntaxNode &argument) {
    auto transfer = program_.transfers.find(&argument);
    if (transfer == program_.transfers.end() || transfer->second != Transfer::MoveLocal)
        return;
    if (compilerMutation() == 201) // mutation 201: the sender keeps its reference
        return;
    const SyntaxNode *name = &argument;
    while (name->kind == NodeKind::Paren || name->kind == NodeKind::MoveArgument)
        name = name->children[0];
    const Binding &binding = *scopes_.findBinding(std::string(name->text));
    if (binding.cell)
        return; // emptied before the check (holdOperand)
    Ty slot = slotTypeOf(context_.concrete(binding.type));
    auto *variable = static_cast<hir::Var *>(binding.value);
    hir::Var *old = counting_.aliasOf(slot, variable, "moved");
    builder_.assignTo(builder_.copy(types_.hirType(slot), optionals_.optionalNone(slot)), variable);
    counting_.releaseValue({old, Own::Owned, slot});
}

// `ch.send(x)` of a counted value goes to the runtime from the call site: the sender has to give
// up every reference of its own before the value is visible, because the receiver may release it
// on another processor at once and the count is not atomic. So the runtime gets exactly one.
Val TransferEmitter::emitSend(const SyntaxNode &argument, const Val &channel, const Val &moved,
                              Val value) {
    hir::Value *self =
        builder_.refBits(types_.hirType(context_.concrete(channel.type)), channel.value);
    if (value.own != Own::Owned) {
        counting_.retainValue(value);
        value.own = Own::Owned;
    }
    emptyMovedLocal(argument);
    if (!isShareTransfer(argument))
        emitTransferCheck(argument, moved);
    hir::Value *taken = builder_.callRuntime(builder_.boolType(), "rt_channel_send",
                                             {self, handles_.toSlot(value)});
    counting_.releaseIfOwned(channel);
    return {taken, Own::Plain, Ty::Bool};
}

// What the call still needs gets a reference of its own before dead locals let go of theirs. A
// moved local is the exception: its reference is the one handed over.
void TransferEmitter::holdOperand(const SyntaxNode &argument, Val &value) {
    auto transfer = program_.transfers.find(&argument);
    bool moved = transfer != program_.transfers.end() && transfer->second != Transfer::Temporary;
    if (!isReferenceTy(value.type))
        return;
    // a value read from a local must be a snapshot: the local's slot is overwritten below
    Ty type = context_.concrete(value.type);
    if (value.value->vkind == hir::ValueKind::Inst && isBoxed(type)) {
        Val boxed = counting_.spill({value.value, value.own, type});
        value.value = builder_.optUnwrap(types_.hirType(type), boxed.value);
    } else if (value.value->vkind == hir::ValueKind::Inst && type == Ty::String) {
        value.value = counting_.aliasOf(type, value.value, "held");
    }
    const SyntaxNode *name = &argument;
    while (name->kind == NodeKind::Paren || name->kind == NodeKind::MoveArgument ||
           name->kind == NodeKind::ShareArgument)
        name = name->children[0];
    const Binding *binding = moved && name->kind == NodeKind::Name
                                 ? scopes_.findBinding(std::string(name->text))
                                 : nullptr;
    if (binding != nullptr && binding->cell) { // reading a cell took a reference of its own
        if (transfer->second == Transfer::MoveLocal) {
            cells_.emptyCell(*binding);
        } else {
            counting_.releaseValue(value);
            value.own = Own::Borrowed;
        }
        return;
    }
    if (moved || value.own == Own::Owned)
        return;
    counting_.retainValue(value);
    value.own = Own::Owned;
}

// K-121/14: before the uniqueness check, the locals nothing reads after this send or spawn give up
// their references. Only here: code without threads is not touched.
void TransferEmitter::releaseDeadLocals(const SyntaxNode &call,
                                        const std::vector<const SyntaxNode *> &arguments) {
    auto live = program_.liveAfter.find(&call);
    if (live == program_.liveAfter.end() ||
        compilerMutation() == 205) // mutation 205: dead locals keep their references
        return;
    std::unordered_set<std::string> moved;
    for (const SyntaxNode *argument : arguments) {
        auto transfer = program_.transfers.find(argument);
        if (transfer == program_.transfers.end() || transfer->second == Transfer::Temporary)
            continue;
        while (argument->kind == NodeKind::Paren || argument->kind == NodeKind::MoveArgument ||
               argument->kind == NodeKind::ShareArgument)
            argument = argument->children[0];
        moved.insert(std::string(argument->text));
    }
    for (const Scope &scope : state_.scopes) // a mutex an open `lock` block borrows stays alive
        if (!scope.unlock.borrowedFrom.empty())
            moved.insert(scope.unlock.borrowedFrom);
    for (Scope &scope : state_.scopes) {
        std::vector<std::string> names;
        for (const auto &entry : scope.names)
            if (live->second.count(entry.first) == 0 && moved.count(entry.first) == 0)
                names.push_back(entry.first);
        std::sort(names.begin(), names.end()); // the same program on every run
        for (const std::string &name : names) {
            const Binding &binding = scope.names.at(name);
            Ty type = context_.concrete(binding.type);
            Ty value = type.is(TyKind::Optional) ? type.element() : type;
            if (binding.capture >= 0 || binding.cell ||
                !(value.is(TyKind::Array) || value.is(TyKind::Struct)))
                continue;
            for (const Local &local : scope.references)
                if (local.variable == binding.value) {
                    auto stamp = state_.localStamps.find(local.variable);
                    builder_.release(types_.hirType(local.slotType), local.variable,
                                     stamp == state_.localStamps.end() ? nullptr : stamp->second);
                    builder_.assignTo(builder_.copy(types_.hirType(local.slotType),
                                                    types_.zeroValue(local.slotType)),
                                      local.variable);
                }
        }
    }
}

// A negative channel capacity panics where the channel is created.
Val TransferEmitter::checkedCapacity(const SyntaxNode &node, const Val &capacity) {
    hir::Type *intT = types_.hirType(Ty::Int);
    hir::Var *value = builder_.declareVariable(intT, context_.uniqueName("capacity"),
                                               builder_.constSigned(intT, 0));
    builder_.markVariableArtificial(value);
    builder_.assignTo(builder_.copy(intT, capacity.value), value);
    hir::Block *negative = builder_.declareBlock(context_.uniqueName("capacity.negative"));
    hir::Block *fine = builder_.declareBlock(context_.uniqueName("capacity.fine"));
    builder_.condBr(builder_.compare(hir::Op::Lt, intT, value, builder_.constSigned(intT, 0)),
                    negative, fine);
    flow_.startBlock(negative);
    callSites_.emitPanic(node, 13); // PANIC_CHANNEL_CAPACITY (src/runtime/rt.h)
    flow_.startBlock(fine);
    return {value, Own::Plain, Ty::Int};
}

} // namespace saqut::compiler::emit
