// HIR generation: arrays and built-in members (issue #333, DECISIONS.md L-9-L-10). The RC rules
// that need a container live here: an element read is borrowed (`array_get`); rule 10 retains it
// before an owned temporary base is released; rule 4 releases an overwritten element after the
// write; storing into an array takes a count of its own (rule 6).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"
#include "frontend/SyntaxTree.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

hir::Value *HirEmitter::toIndex(hir::Value *intValue) {
    return builder_.conv(hirType(Ty::Int), intValue, hirType(Ty::Long));
}

hir::Value *HirEmitter::toInt(hir::Value *longValue) {
    return builder_.conv(hirType(Ty::Long), longValue, hirType(Ty::Int));
}

HirEmitter::Val HirEmitter::emitArrayLiteral(const SyntaxNode &node) {
    std::vector<const SyntaxNode *> items(node.children.begin(), node.children.end());
    std::vector<Val> values = emitOperands(items);
    locate(node);
    return arrayOf(values, typeOf(node));
}

// A new array holding `values` (already evaluated): an owned value moves in, a borrowed one is
// retained.
HirEmitter::Val HirEmitter::arrayOf(const std::vector<Val> &values, Ty type) {
    Ty element = type.element();
    hir::Type *elementT = hirType(element);
    hir::Value *count =
        builder_.constSigned(hirType(Ty::Long), static_cast<int64_t>(values.size()));
    hir::Instruction *array = builder_.arrayNew(elementT, count);
    for (Val value : values) {
        value = convertTo(value, element);
        if (value.own == Own::Borrowed)
            retainValue(value); // rule 6: the array keeps its own count
        builder_.arrayPush(elementT, array, value.value);
    }
    return {array, Own::Owned, type};
}

// `a[i]`: a borrowed element. Rule 10: when the base is an owned temporary (`make()[0]`) the
// element is retained before the base is released (rule 3).
HirEmitter::Val HirEmitter::emitIndex(const SyntaxNode &node) {
    std::vector<Val> operands = emitOperands({node.children[0], node.children[1]});
    locate(node);
    Ty element = typeOf(node);
    const Val &base = operands[0];
    hir::Instruction *value =
        builder_.arrayGet(hirType(element), base.value, toIndex(operands[1].value));
    bool reference = isReferenceTy(element);
    Val result{value, reference ? Own::Borrowed : Own::Plain, element, reference};
    if (base.own == Own::Owned) {
        if (reference && compilerMutation() != 42) { // mutation 42: rule 10 is skipped
            retainValue(result);
            result.own = Own::Owned;
            result.fromContainer = false;
        }
        releaseValue(base);
    }
    return result;
}

HirEmitter::Val HirEmitter::emitMember(const SyntaxNode &node) {
    BuiltinMember member = program_.builtinMembers.at(&node);
    if (member == BuiltinMember::EnumValue)
        return emitEnumValue(node);
    Ty type = typeOf(node);
    if (member == BuiltinMember::TypeMaximum || member == BuiltinMember::TypeMinimum) {
        __int128 bound =
            member == BuiltinMember::TypeMaximum ? integerMaximum(type) : integerMinimum(type);
        hir::Type *hirT = hirType(type);
        if (isSignedIntegerTy(type))
            return {builder_.constSigned(hirT, static_cast<int64_t>(bound)), Own::Plain, type};
        return {builder_.constInt(hirT, static_cast<uint64_t>(bound)), Own::Plain, type};
    }
    Val base = emitExpression(*node.children[0]);
    locate(node);
    if (member == BuiltinMember::ChannelLength || member == BuiltinMember::ChannelCapacity)
        return emitChannelMember(member, base);
    hir::Value *length = nullptr;
    Ty baseType = typeOf(*node.children[0]);
    if (member == BuiltinMember::ArrayLength)
        length = builder_.arrayLen(hirType(baseType.element()), base.value);
    else if (member == BuiltinMember::StringByteLength)
        length = builder_.stringLen(base.value);
    else // StringLength: Unicode code points (DECISIONS.md L-10.4), counted by std `letterCount`
        length = builder_.call(standardFunction("letterCount"), {base.value});
    Val result{member == BuiltinMember::StringLength ? length : toInt(length), Own::Plain, Ty::Int};
    releaseIfOwned(base);
    return result;
}

HirEmitter::Val HirEmitter::emitMethodCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    if (program_.callbacks.count(&node) != 0) { // `onMessage` is not a call of the method
        emitCallback(node);
        return {nullptr, Own::Plain, Ty::Void};
    }
    if (program_.methodCalls.count(&callee) != 0)
        return emitClassMethodCall(node);
    BuiltinMember member = program_.builtinMembers.at(&callee);
    if (member == BuiltinMember::WeakGet)
        return emitWeakGet(node);
    if (member == BuiltinMember::TypeCreate)
        return emitTypeCreate(node);
    if (member == BuiltinMember::EnumFrom)
        return emitEnumFrom(node);
    if (member == BuiltinMember::StandardFunction) { // `s.trim()`: the receiver goes first
        std::vector<const SyntaxNode *> argumentNodes;
        if (!program_.callTargets.at(&node)->typeMember) // `int.parse(s)`: the type is no value
            argumentNodes.push_back(callee.children[0]);
        argumentNodes.insert(argumentNodes.end(), node.children.begin() + 1, node.children.end());
        return emitCallTo(node, *program_.callTargets.at(&node), argumentNodes);
    }
    // ArrayPush: `a.push(v)` moves v into the array (rule 6: a borrowed v is retained first).
    std::vector<Val> operands = emitOperands({callee.children[0], node.children[1]});
    locate(node);
    const Val &array = operands[0];
    Ty element = typeOf(*callee.children[0]).element();
    Val value = convertTo(operands[1], element);
    if (value.own == Own::Borrowed && compilerMutation() != 43) // mutation 43: push borrows
        retainValue(value);
    if (state_.lockDepth > 0 && isReferenceTy(element))
        value = enterProtected(array, {value.value, Own::Owned, element});
    builder_.arrayPush(hirType(element), array.value, value.value);
    releaseIfOwned(array);
    return {nullptr, Own::Plain, Ty::Void};
}

// `T.create(n)`: n zero values (`array_new_zero`), or n empty strings; `T.create(n, v)`: n times
// v. A negative n panics in `array_new` (invalid array capacity).
HirEmitter::Val HirEmitter::emitTypeCreate(const SyntaxNode &node) {
    Ty type = typeOf(node);
    Ty element = type.element();
    hir::Type *elementT = hirType(element);
    hir::Type *longT = hirType(Ty::Long);
    std::vector<const SyntaxNode *> argumentNodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = emitOperands(argumentNodes);
    locate(node);
    hir::Value *requested = toIndex(arguments[0].value);
    if (arguments.size() == 1 && element != Ty::String)
        return {builder_.arrayNewZero(elementT, requested), Own::Owned, type};
    // the count is read again in the loop's condition block: it lives in a $variable
    hir::Var *count =
        builder_.declareVariable(longT, uniqueName("create.n"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(count);
    builder_.assignTo(static_cast<hir::Instruction *>(requested), count);
    Val fill = arguments.size() == 2 ? arguments[1]
                                     : Val{builder_.stringConst(""), Own::Borrowed, Ty::String};
    hir::Var *array = declareLocal(type, "create");
    builder_.markVariableArtificial(array);
    builder_.assignTo(builder_.optSome(hirType(type), builder_.arrayNew(elementT, count)), array);
    hir::Var *index =
        builder_.declareVariable(longT, uniqueName("create.i"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(index);
    // the initial value is set once per function call; a loop around this needs a fresh 0
    builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    Val kept = fill.value->vkind == hir::ValueKind::Inst ? spill(fill) : fill;
    hir::Block *condition = builder_.declareBlock(uniqueName("create.cond"));
    hir::Block *body = builder_.declareBlock(uniqueName("create.body"));
    hir::Block *end = builder_.declareBlock(uniqueName("create.end"));
    Chunks chunks = beginChunks(index, count, end);
    builder_.br(condition);
    startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, chunkBound(chunks, count)), body,
                    chunks.active ? chunks.done : end);
    startBlock(body);
    hir::Value *value = kept.value;
    if (value->vkind == hir::ValueKind::Var && state_.boxed.count(static_cast<hir::Var *>(value)))
        value = builder_.optUnwrap(elementT, value);
    retainValue({value, Own::Borrowed, element}); // every element keeps its own count
    builder_.arrayPush(elementT, builder_.optUnwrap(hirType(type), array), value);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    if (!chunks.active)
        emitSafepoint();
    builder_.br(condition);
    finishChunks(chunks, index, count, end);
    startBlock(end);
    hir::Value *result = builder_.optUnwrap(hirType(type), array);
    if (kept.own == Own::Owned) {
        hir::Value *fillValue = kept.value;
        if (fillValue->vkind == hir::ValueKind::Var &&
            state_.boxed.count(static_cast<hir::Var *>(fillValue)))
            fillValue = builder_.optUnwrap(elementT, fillValue);
        releaseValue({fillValue, Own::Owned, element});
    }
    return {result, Own::Owned, type};
}

// `a[i] = v` and `a[i] op= v`. Rule 4: the old element is read, the new one written, then the old
// one released (`a[0] = a[0]` keeps working: the new value was retained first).
void HirEmitter::emitIndexAssignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    std::vector<Val> operands =
        emitOperands({target.children[0], target.children[1], node.children[1]});
    locate(node);
    Ty element = typeOf(target);
    hir::Type *elementT = hirType(element);
    const Val &array = operands[0];
    hir::Value *index = toIndex(operands[1].value);
    Val value = convertTo(operands[2], element);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        Val current{builder_.arrayGet(elementT, array.value, index),
                    isReferenceTy(element) ? Own::Borrowed : Own::Plain, element};
        Val combined = applyBinary(op, element, current, value);
        releaseIfOwned(value);
        value = combined;
    }
    if (!isReferenceTy(element)) {
        builder_.arraySet(elementT, array.value, index, value.value);
        releaseIfOwned(array);
        return;
    }
    if (value.own == Own::Borrowed)
        retainValue(value); // rule 6
    hir::Instruction *old = builder_.arrayGet(elementT, array.value, index);
    if (state_.lockDepth > 0)
        value = enterProtected(array, {value.value, Own::Owned, element});
    builder_.arraySet(elementT, array.value, index, value.value);
    if (compilerMutation() != 39) // mutation 39: rule 4, the old element leaks
        releaseValue({old, Own::Owned, element});
    releaseIfOwned(array);
}

// `for (const e : T in values) { ... }` lowered to an index loop (#309 round 5). The array is kept
// (retained) for the whole loop, so reassigning the name it came from cannot free it; its length
// is read once and checked again before every round (a change panics).
static bool usesForeachIndex(const SyntaxNode &node) {
    if (node.kind == NodeKind::Call && !node.children.empty() &&
        node.children[0]->kind == NodeKind::Name && node.children[0]->text == "__foreach_index")
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && usesForeachIndex(*child))
            return true;
    return false;
}

void HirEmitter::emitForEach(const SyntaxNode &node) {
    PollScope pollScope(*this, *node.children[2]);
    if (program_.channelLoops.count(&node) != 0) {
        emitChannelForEach(node);
        return;
    }
    const SyntaxNode *bytesOf = bytesSubject(*node.children[1]);
    if (bytesOf != nullptr || typeOf(*node.children[1]) == Ty::String) {
        emitStringForEach(node);
        return;
    }
    pushScope();
    Ty arrayType = typeOf(*node.children[1]);
    Ty element = arrayType.element();
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *elementT = hirType(element);
    Val sequence = emitExpression(*node.children[1]);
    hir::Var *array = declareLocal(arrayType, "each");
    builder_.markVariableArtificial(array);
    storeIntoVariable(array, sequence, true);
    keepReference(array, arrayType, declaredType(*node.children[1]));
    hir::Value *first = builder_.optUnwrap(hirType(arrayType), array);
    hir::Var *length =
        builder_.declareVariable(longT, uniqueName("each.length"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(length);
    builder_.assignTo(builder_.arrayLen(elementT, first), length);
    if (usesForeachIndex(
            *node.children[2])) // one range check of the length: every index below it fits an int
                                // (the optimizer then drops the per-index checks)
        builder_.conv(longT, length, hirType(Ty::Int));
    hir::Var *index =
        builder_.declareVariable(longT, uniqueName("each.i"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(index);
    if (compilerMutation() != 45) // mutation 45: a nested for-each does not restart at 0
        builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    hir::Block *condition = builder_.declareBlock(uniqueName("each.cond"));
    hir::Block *changed = builder_.declareBlock(uniqueName("each.changed"));
    hir::Block *check = builder_.declareBlock(uniqueName("each.check"));
    hir::Block *body = builder_.declareBlock(uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(uniqueName("each.end"));
    Chunks chunks = beginChunks(index, length, end);
    if (chunks.active && usesForeachIndex(*node.children[2])) {
        // the end of a chunk passes through one checked i32 round trip per chunk: below it every
        // index fits an int
        hir::Type *intTy = hirType(Ty::Int);
        builder_.assignTo(builder_.conv(intTy, builder_.conv(longT, chunks.limit, intTy), longT),
                          chunks.limit);
    }
    builder_.br(condition);
    startBlock(condition);
    hir::Value *current =
        builder_.arrayLen(elementT, builder_.optUnwrap(hirType(arrayType), array));
    hir::Value *same = builder_.compare(Op::Eq, longT, current, length);
    if (compilerMutation() == 44) // mutation 44: a length change is not detected
        same = builder_.constBool(true);
    builder_.condBr(same, check, changed);
    startBlock(changed);
    emitPanic(node, 9, state_.siteFile != nullptr); // PANIC_LENGTH_CHANGED (src/runtime/rt.h)
    startBlock(check);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, chunkBound(chunks, length)), body,
                    chunks.active ? chunks.done : end);
    startBlock(body);
    state_.loops.push_back({end, step, state_.scopes.size()});
    state_.eachIndices.push_back(index);
    pushScope();
    hir::Value *item =
        builder_.arrayGetUnchecked(elementT, builder_.optUnwrap(hirType(arrayType), array), index);
    hir::Var *variable = declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    storeIntoVariable(variable,
                      {item, isReferenceTy(element) ? Own::Borrowed : Own::Plain, element}, true);
    state_.scopes.back().names[std::string(node.text)] = {variable, element};
    Ty whole = declaredType(*node.children[1]);
    keepReference(variable, element,
                  whole.isShared() ? Ty::sharedOf(whole.element()) : whole.element());
    boxLoopVariable(node, element);
    emitBlock(*node.children[2], false);
    popScope();
    if (!state_.terminated)
        builder_.br(step);
    state_.eachIndices.pop_back();
    state_.loops.pop_back();
    startBlock(step);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    if (!chunks.active)
        emitSafepoint();
    builder_.br(condition);
    finishChunks(chunks, index, length, end);
    startBlock(end);
    popScope();
}

// A panic raised by the frontend's own checks: rt_panic_at(file, code, line, column).
// `atCaller`: inside a std function that got the call site of its caller: the panic points there.
void HirEmitter::emitPanic(const SyntaxNode &at, int code, bool atCaller) {
    hir::Type *intT = hirType(Ty::Int);
    hir::Function *panic = runtimeExtern(hir::RuntimeId::rt_panic_at);
    const frontend::SourceFile &file = fileOf(at);
    frontend::LineColumn position = file.lineColumn(at.span.begin);
    if (atCaller) {
        builder_.call(panic, {state_.siteFile, builder_.constSigned(intT, code), state_.siteLine, state_.siteColumn});
        builder_.unreachable();
        state_.terminated = true;
        return;
    }
    builder_.call(panic, {builder_.stringConst(file.name()), builder_.constSigned(intT, code),
                          builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                          builder_.constSigned(intT, static_cast<int64_t>(position.column))});
    builder_.unreachable();
    state_.terminated = true;
}

} // namespace saqut::compiler
