// HIR generation: the thread boundary (DECISIONS.md K-120, K-121). The backend knows no threads or
// channels:
//  - `copy x` is a runtime deep copy of the object graph;
//  - a moved value is checked to be unreferenced elsewhere (rt_transfer_check), then the local is
//  emptied;
//  - `spawn f(a, b)` packs the values into an obj, hands its reference to a new green thread as an
//  i64
//    (ref_bits) and a thunk there calls `f` and releases it;
//  - `for (x in channel)` calls `receive` until it gives null.
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

HirEmitter::Val HirEmitter::emitCopy(const SyntaxNode &node) {
    Val value = emitExpression(*node.children[0]);
    Ty type = concrete(value.type);
    if (!isMovableTy(type) ||
        compilerMutation() == 199) // mutation 199: `copy` hands over the original
        return value;
    locate(node);
    hir::Type *reference = hirType(type);
    hir::Value *bits = builder_.refBits(reference, value.value);
    // the argument of `send` or `spawn` is marked while it is copied: no second walk
    const char *copier =
        program_.crossingCopies.count(&node) != 0 ? "rt_deep_copy_crossing" : "rt_deep_copy";
    hir::Value *copied = builder_.callRuntime(hirType(Ty::Long), copier, {bits});
    hir::Value *result = builder_.bitsRef(reference, copied);
    releaseIfOwned(value);
    return {result, Own::Owned, value.type};
}

void HirEmitter::markShareable(hir::Type *type, int depth) {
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
void HirEmitter::emitTransferCheck(const SyntaxNode &argument, const Val &value) {
    if (program_.transfers.count(&argument) == 0 || !isMovableTy(concrete(value.type)))
        return;
    if (compilerMutation() ==
        200) // mutation 200: a moved value is not checked for other references
        return;
    frontend::LineColumn position = fileOf(argument).lineColumn(argument.span.begin);
    hir::Type *intT = hirType(Ty::Int);
    hir::Value *bits = builder_.refBits(hirType(value.type), value.value);
    if (program_.transfers.at(&argument) == Transfer::Share)
        markShareable(hirType(value.type));
    const char *check = program_.transfers.at(&argument) == Transfer::Share ? "rt_share_freeze"
                                                                            : "rt_transfer_check";
    builder_.callRuntime(builder_.voidType(), check,
                         {bits, builder_.stringConst(fileOf(argument).name()),
                          builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                          builder_.constSigned(intT, static_cast<int64_t>(position.column))});
}

bool HirEmitter::isShareTransfer(const SyntaxNode &argument) const {
    auto transfer = program_.transfers.find(&argument);
    return transfer != program_.transfers.end() &&
           (transfer->second == Transfer::Share ||
            compilerMutation() == 228); // mutation 228: a move too is checked before the release
}

// After a move the sender's slot holds null: it gives up its reference, and the scope end releases
// nothing.
void HirEmitter::emptyMovedLocal(const SyntaxNode &argument) {
    auto transfer = program_.transfers.find(&argument);
    if (transfer == program_.transfers.end() || transfer->second != Transfer::MoveLocal)
        return;
    if (compilerMutation() == 201) // mutation 201: the sender keeps its reference
        return;
    const SyntaxNode *name = &argument;
    while (name->kind == NodeKind::Paren || name->kind == NodeKind::MoveArgument)
        name = name->children[0];
    const Binding &binding = *findBinding(std::string(name->text));
    if (binding.cell)
        return; // emptied before the check (holdOperand)
    Ty slot = slotTypeOf(concrete(binding.type));
    auto *variable = static_cast<hir::Var *>(binding.value);
    hir::Var *old = aliasOf(slot, variable, "moved");
    builder_.assignTo(builder_.copy(hirType(slot), optionalNone(slot)), variable);
    releaseValue({old, Own::Owned, slot});
}

// `ch.send(x)` of a counted value goes to the runtime from the call site: the sender has to give
// up every reference of its own before the value is visible, because the receiver may release it
// on another processor at once and the count is not atomic. So the runtime gets exactly one.
HirEmitter::Val HirEmitter::emitSend(const SyntaxNode &argument, const Val &channel,
                                     const Val &moved, Val value) {
    hir::Value *self = builder_.refBits(hirType(concrete(channel.type)), channel.value);
    if (value.own != Own::Owned) {
        retainValue(value);
        value.own = Own::Owned;
    }
    emptyMovedLocal(argument);
    if (!isShareTransfer(argument))
        emitTransferCheck(argument, moved);
    hir::Value *taken =
        builder_.callRuntime(builder_.boolType(), "rt_channel_send", {self, toSlot(value)});
    releaseIfOwned(channel);
    return {taken, Own::Plain, Ty::Bool};
}

// What the call still needs gets a reference of its own before dead locals let go of theirs. A
// moved local is the exception: its reference is the one handed over.
void HirEmitter::holdOperand(const SyntaxNode &argument, Val &value) {
    auto transfer = program_.transfers.find(&argument);
    bool moved = transfer != program_.transfers.end() && transfer->second != Transfer::Temporary;
    if (!isReferenceTy(value.type))
        return;
    // a value read from a local must be a snapshot: the local's slot is overwritten below
    Ty type = concrete(value.type);
    if (value.value->vkind == hir::ValueKind::Inst && isBoxed(type)) {
        Val boxed = spill({value.value, value.own, type});
        value.value = builder_.optUnwrap(hirType(type), boxed.value);
    } else if (value.value->vkind == hir::ValueKind::Inst && type == Ty::String) {
        value.value = aliasOf(type, value.value, "held");
    }
    const SyntaxNode *name = &argument;
    while (name->kind == NodeKind::Paren || name->kind == NodeKind::MoveArgument ||
           name->kind == NodeKind::ShareArgument)
        name = name->children[0];
    const Binding *binding =
        moved && name->kind == NodeKind::Name ? findBinding(std::string(name->text)) : nullptr;
    if (binding != nullptr && binding->cell) { // reading a cell took a reference of its own
        if (transfer->second == Transfer::MoveLocal) {
            emptyCell(*binding);
        } else {
            releaseValue(value);
            value.own = Own::Borrowed;
        }
        return;
    }
    if (moved || value.own == Own::Owned)
        return;
    retainValue(value);
    value.own = Own::Owned;
}

// K-121/14: before the uniqueness check, the locals nothing reads after this send or spawn give up
// their references. Only here: code without threads is not touched.
void HirEmitter::releaseDeadLocals(const SyntaxNode &call,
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
            Ty type = concrete(binding.type);
            Ty value = type.is(TyKind::Optional) ? type.element() : type;
            if (binding.capture >= 0 || binding.cell ||
                !(value.is(TyKind::Array) || value.is(TyKind::Struct)))
                continue;
            for (const Local &local : scope.references)
                if (local.variable == binding.value) {
                    auto stamp = state_.localStamps.find(local.variable);
                    builder_.release(hirType(local.slotType), local.variable,
                                     stamp == state_.localStamps.end() ? nullptr : stamp->second);
                    builder_.assignTo(
                        builder_.copy(hirType(local.slotType), zeroValue(local.slotType)),
                        local.variable);
                }
        }
    }
}

// A negative channel capacity panics where the channel is created.
HirEmitter::Val HirEmitter::checkedCapacity(const SyntaxNode &node, const Val &capacity) {
    hir::Type *intT = hirType(Ty::Int);
    hir::Var *value =
        builder_.declareVariable(intT, uniqueName("capacity"), builder_.constSigned(intT, 0));
    builder_.markVariableArtificial(value);
    builder_.assignTo(builder_.copy(intT, capacity.value), value);
    hir::Block *negative = builder_.declareBlock(uniqueName("capacity.negative"));
    hir::Block *fine = builder_.declareBlock(uniqueName("capacity.fine"));
    builder_.condBr(builder_.compare(hir::Op::Lt, intT, value, builder_.constSigned(intT, 0)),
                    negative, fine);
    startBlock(negative);
    emitPanic(node, 13); // PANIC_CHANNEL_CAPACITY (src/runtime/rt.h)
    startBlock(fine);
    return {value, Own::Plain, Ty::Int};
}

void HirEmitter::emitSpawn(const SyntaxNode &node) {
    const SyntaxNode &call = *node.children[0];
    FunctionInfo &target = *program_.spawns.at(&call);
    TypeBindings callBindings;
    if (!target.typeParameters.empty()) {
        const std::vector<Ty> &written = program_.typeArguments.at(&call);
        for (size_t i = 0; i < written.size(); ++i)
            callBindings.push_back({target.typeParameters[i], concrete(written[i])});
    }
    std::vector<const SyntaxNode *> nodes(call.children.begin() + 1, call.children.end());
    std::vector<Val> arguments = emitOperands(nodes);
    locate(node);
    for (size_t i = 0; i < nodes.size(); ++i)
        holdOperand(*nodes[i], arguments[i]);
    releaseDeadLocals(call, nodes);
    locate(node);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (isShareTransfer(*nodes[i]))
            emitTransferCheck(*nodes[i], arguments[i]);
    const std::vector<Val> moved = arguments;
    std::vector<Ty> types;
    for (size_t i = 0; i < arguments.size(); ++i) {
        types.push_back(substitute(target.parameters[i], callBindings));
        arguments[i] = convertTo(arguments[i], types[i]);
        if (arguments[i].own != Own::Owned) // the new thread owns a reference of its own
            retainValue(arguments[i]);
    }
    for (size_t i = 0; i < nodes.size(); ++i)
        emptyMovedLocal(*nodes[i]);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (!isShareTransfer(*nodes[i]))
            emitTransferCheck(*nodes[i], moved[i]);

    SpawnThunk thunk;
    if (!callBindings.empty()) {
        std::vector<Ty> bound;
        for (const auto &binding : callBindings)
            bound.push_back(binding.second);
        thunk.callee = functionInstance(target, bound);
    } else {
        thunk.callee = hirFunctions_.at(&target);
    }
    std::string number = std::to_string(++counter_);
    hir::Type *longT = hirType(Ty::Long);
    hir::Value *bits = builder_.constSigned(longT, 0);
    if (!arguments.empty()) {
        thunk.arguments = builder_.declareObject("sqt.spawn.arguments." + number);
        std::vector<hir::FieldValue> fields;
        for (size_t i = 0; i < arguments.size(); ++i) {
            builder_.addField(thunk.arguments, "a" + std::to_string(i), hirType(types[i]));
            fields.push_back({static_cast<int>(i), arguments[i].value});
        }
        hir::Value *box = builder_.objNew(thunk.arguments->type, fields);
        bits = builder_.refBits(thunk.arguments->type, box);
    }
    thunk.function =
        builder_.declareFunction("sqt.spawn." + number, builder_.voidType(), {longT}, {"argument"});
    builder_.setFunctionDebugName(thunk.function, "spawn " + target.name);
    // where the thread is born, for its panic line (K-128): a constant, one pointer per spawn
    const SyntaxNode *born = &node;
    if (compilerMutation() == 230 && firstSpawn_ != nullptr)
        born = firstSpawn_; // mutation 230: every thread is born at the first `spawn`
    else
        firstSpawn_ = &node;
    const frontend::SourceFile &file = fileOf(*born);
    frontend::LineColumn position = file.lineColumn(born->span.begin);
    std::string site = std::string(file.name()) + ":" + std::to_string(position.line) + ":" +
                       std::to_string(position.column);
    builder_.callRuntime(
        longT, "rt_spawn_with",
        {builder_.functionReference(thunk.function), bits, builder_.stringConst(site)});
    thunks_.push_back(thunk);
}

void HirEmitter::emitSpawnThunks() {
    for (const SpawnThunk &thunk : thunks_) {
        builder_.beginFunction(thunk.function);
        builder_.clearCurrentLocation();
        hir::Value *box = nullptr;
        std::vector<hir::Value *> values;
        if (thunk.arguments != nullptr) {
            box = builder_.bitsRef(thunk.arguments->type, thunk.function->params[0].get());
            for (size_t i = 0; i < thunk.arguments->fields.size(); ++i)
                values.push_back(
                    builder_.fieldGet(thunk.arguments->type, box, static_cast<int>(i)));
        }
        builder_.call(thunk.callee, values);
        if (box != nullptr && compilerMutation() != 202) // mutation 202: the argument box leaks
            builder_.release(thunk.arguments->type, box);
        builder_.retVoid();
        roots_.instrument(thunk.function);
        builder_.endFunction();
    }
}

void HirEmitter::emitChannelForEach(const SyntaxNode &node) {
    pushScope();
    Ty channelType = concrete(typeOf(*node.children[1]));
    Ty element = channelType.parameters()[0];
    Ty optional = Ty::optionalOf(element);
    FunctionInfo &receive = *program_.channelLoops.at(&node);
    Val sequence = emitExpression(*node.children[1]);
    hir::Var *channel = declareLocal(channelType, "each.channel");
    builder_.markVariableArtificial(channel);
    storeIntoVariable(channel, sequence, true);
    keepReference(channel, channelType);
    // the elements keep their `shared` marks only in the declared type of the channel
    Ty carried = declaredType(*node.children[1]).parameters()[0];
    hir::Var *next = declareLocal(optional, "each.next");
    builder_.markVariableArtificial(next);
    keepReference(next, optional, Ty::optionalOf(carried));
    hir::Block *condition = builder_.declareBlock(uniqueName("each.cond"));
    hir::Block *body = builder_.declareBlock(uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(uniqueName("each.end"));
    builder_.br(condition);
    startBlock(condition);
    locate(node);
    Val handle = readBinding({channel, channelType});
    hir::Value *received = builder_.call(methodFunction(receive, channelType), {handle.value});
    storeIntoVariable(next, {received, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional},
                      false);
    builder_.condBr(optionalHas(optional, next), body, end);
    startBlock(body);
    state_.loops.push_back({end, step, state_.scopes.size()});
    pushScope();
    hir::Value *item = optionalGet(optional, next);
    hir::Var *variable = declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    storeIntoVariable(variable,
                      {item, isReferenceTy(element) ? Own::Borrowed : Own::Plain, element}, true);
    state_.scopes.back().names[std::string(node.text)] = {variable, element};
    keepReference(variable, element, carried);
    if (isReferenceTy(optional)) { // the loop variable is the only owner, so the body may move it
        hir::Var *old = aliasOf(optional, next, "received");
        builder_.assignTo(builder_.copy(hirType(optional), optionalNone(optional)), next);
        releaseValue({old, Own::Owned, optional});
    }
    boxLoopVariable(node, element);
    emitBlock(*node.children[2], false);
    popScope();
    if (!state_.terminated)
        builder_.br(step);
    state_.loops.pop_back();
    startBlock(step);
    emitSafepoint();
    builder_.br(condition);
    startBlock(end);
    popScope();
}

} // namespace saqut::compiler
