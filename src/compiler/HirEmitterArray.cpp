// HIR generation: arrays and built-in members (issue #333, DECISIONS.md L-9-L-10). The RC rules
// that need a container live here: an element read is borrowed (`array_get`); rule 10 retains it
// before an owned temporary base is released; rule 4 releases an overwritten element after the
// write; storing into an array takes a count of its own (rule 6).
#include "compiler/CompilerMutation.h"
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
    hir::Value *length = nullptr;
    Ty baseType = typeOf(*node.children[0]);
    if (member == BuiltinMember::ArrayLength)
        length = builder_.arrayLen(hirType(baseType.element()), base.value);
    else if (member == BuiltinMember::StringByteLength)
        length = builder_.stringLen(base.value);
    else // StringLength: Unicode code points (DECISIONS.md L-10.4)
        length = builder_.call(codePointCounter(), {base.value});
    Val result{toInt(length), Own::Plain, Ty::Int};
    releaseIfOwned(base);
    return result;
}

HirEmitter::Val HirEmitter::emitMethodCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    if (program_.methodCalls.count(&callee) != 0)
        return emitClassMethodCall(node);
    BuiltinMember member = program_.builtinMembers.at(&callee);
    if (member == BuiltinMember::TypeCreate)
        return emitTypeCreate(node);
    if (member == BuiltinMember::EnumFrom)
        return emitEnumFrom(node);
    // ArrayPush: `a.push(v)` moves v into the array (rule 6: a borrowed v is retained first).
    std::vector<Val> operands = emitOperands({callee.children[0], node.children[1]});
    locate(node);
    const Val &array = operands[0];
    Ty element = typeOf(*callee.children[0]).element();
    Val value = convertTo(operands[1], element);
    if (value.own == Own::Borrowed && compilerMutation() != 43) // mutation 43: push borrows
        retainValue(value);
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
    builder_.br(condition);
    startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, count), body, end);
    startBlock(body);
    hir::Value *value = kept.value;
    if (value->vkind == hir::ValueKind::Var && boxed_.count(static_cast<hir::Var *>(value)))
        value = builder_.optUnwrap(elementT, value);
    retainValue({value, Own::Borrowed, element}); // every element keeps its own count
    builder_.arrayPush(elementT, builder_.optUnwrap(hirType(type), array), value);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    builder_.br(condition);
    startBlock(end);
    hir::Value *result = builder_.optUnwrap(hirType(type), array);
    if (kept.own == Own::Owned) {
        hir::Value *fillValue = kept.value;
        if (fillValue->vkind == hir::ValueKind::Var &&
            boxed_.count(static_cast<hir::Var *>(fillValue)))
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
    builder_.arraySet(elementT, array.value, index, value.value);
    if (compilerMutation() != 39) // mutation 39: rule 4, the old element leaks
        releaseValue({old, Own::Owned, element});
    releaseIfOwned(array);
}

// `for (const e : T in values) { ... }` lowered to an index loop (#309 round 5). The array is kept
// (retained) for the whole loop, so reassigning the name it came from cannot free it; its length
// is read once and checked again before every round (a change panics).
void HirEmitter::emitForEach(const SyntaxNode &node) {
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
    keepReference(array, arrayType);
    hir::Value *first = builder_.optUnwrap(hirType(arrayType), array);
    hir::Var *length =
        builder_.declareVariable(longT, uniqueName("each.length"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(length);
    builder_.assignTo(builder_.arrayLen(elementT, first), length);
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
    builder_.br(condition);
    startBlock(condition);
    hir::Value *current =
        builder_.arrayLen(elementT, builder_.optUnwrap(hirType(arrayType), array));
    hir::Value *same = builder_.compare(Op::Eq, longT, current, length);
    if (compilerMutation() == 44) // mutation 44: a length change is not detected
        same = builder_.constBool(true);
    builder_.condBr(same, check, changed);
    startBlock(changed);
    emitPanic(node, 9); // PANIC_LENGTH_CHANGED (src/runtime/rt.h)
    startBlock(check);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, length), body, end);
    startBlock(body);
    loops_.push_back({end, step, scopes_.size()});
    pushScope();
    hir::Value *item =
        builder_.arrayGetUnchecked(elementT, builder_.optUnwrap(hirType(arrayType), array), index);
    hir::Var *variable = declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    storeIntoVariable(variable,
                      {item, isReferenceTy(element) ? Own::Borrowed : Own::Plain, element}, true);
    scopes_.back().names[std::string(node.text)] = {variable, element};
    keepReference(variable, element);
    emitBlock(*node.children[2], false);
    popScope();
    if (!terminated_)
        builder_.br(step);
    loops_.pop_back();
    startBlock(step);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    builder_.br(condition);
    startBlock(end);
    popScope();
}

// `for (const c : uint in s)` gives the code points of a string, `for (const b : byte in s.bytes())`
// its bytes (DECISIONS.md K-76). A string cannot change, so there is no length check; the byte reads
// need no bounds check either (K-77): the loop keeps 0 <= i < byteLength and a string is always
// valid UTF-8 (K-5), so a lead byte is followed by all of its continuation bytes. No allocation.
void HirEmitter::emitStringForEach(const SyntaxNode &node) {
    const SyntaxNode *bytesOf = bytesSubject(*node.children[1]);
    bool bytes = bytesOf != nullptr;
    pushScope();
    Ty element = bytes ? Ty::Byte : Ty::Uint;
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *byteT = hirType(Ty::Byte);
    hir::Type *wideT = hirType(Ty::Uint);
    Val sequence = emitExpression(bytes ? *bytesOf : *node.children[1]);
    hir::Var *text = declareLocal(Ty::String, "each");
    builder_.markVariableArtificial(text);
    storeIntoVariable(text, sequence, true);
    keepReference(text, Ty::String);
    hir::Var *length =
        builder_.declareVariable(longT, uniqueName("each.length"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(length);
    builder_.assignTo(builder_.stringLen(text), length);
    hir::Var *index =
        builder_.declareVariable(longT, uniqueName("each.i"), builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(index);
    if (compilerMutation() != 117) // mutation 117: a nested string for-each does not restart at 0
        builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    hir::Var *width =
        builder_.declareVariable(longT, uniqueName("each.width"), builder_.constSigned(longT, 1));
    builder_.markVariableArtificial(width);
    hir::Var *current =
        builder_.declareVariable(wideT, uniqueName("each.cp"), builder_.constInt(wideT, 0));
    builder_.markVariableArtificial(current);
    hir::Block *condition = builder_.declareBlock(uniqueName("each.cond"));
    hir::Block *body = builder_.declareBlock(uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(uniqueName("each.end"));
    builder_.br(condition);
    startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, length), body, end);
    startBlock(body);
    auto byteAt = [&](hir::Value *offset) {
        return builder_.stringGetUnchecked(text, builder_.add(longT, index, offset));
    };
    auto widen = [&](hir::Value *byte) { return builder_.conv(byteT, byte, wideT); };
    auto constant = [&](uint64_t value) { return builder_.constInt(wideT, value); };
    auto longConstant = [&](int64_t value) { return builder_.constSigned(longT, value); };
    hir::Value *item = nullptr;
    if (bytes) {
        item = byteAt(longConstant(0));
    } else {
        // UTF-8 decoding: the lead byte tells how many continuation bytes (10xxxxxx) follow
        // values between blocks travel in variables
        hir::Var *lead =
            builder_.declareVariable(wideT, uniqueName("each.lead"), builder_.constInt(wideT, 0));
        builder_.markVariableArtificial(lead);
        builder_.assignTo(widen(byteAt(longConstant(0))), lead);
        auto continuation = [&](int64_t offset, uint64_t shift) {
            hir::Value *low = builder_.bitAnd(wideT, widen(byteAt(longConstant(offset))),
                                              constant(0x3F));
            return builder_.shiftLeft(wideT, low, constant(shift));
        };
        hir::Block *one = builder_.declareBlock(uniqueName("each.utf8.1"));
        hir::Block *notOne = builder_.declareBlock(uniqueName("each.utf8.n1"));
        hir::Block *two = builder_.declareBlock(uniqueName("each.utf8.2"));
        hir::Block *notTwo = builder_.declareBlock(uniqueName("each.utf8.n2"));
        hir::Block *three = builder_.declareBlock(uniqueName("each.utf8.3"));
        hir::Block *four = builder_.declareBlock(uniqueName("each.utf8.4"));
        hir::Block *decoded = builder_.declareBlock(uniqueName("each.utf8.done"));
        builder_.condBr(builder_.compare(Op::Lt, wideT, lead, constant(0x80)), one, notOne);
        startBlock(one);
        builder_.assignTo(builder_.copy(wideT, lead), current);
        builder_.assignTo(builder_.copy(longT, longConstant(1)), width);
        builder_.br(decoded);
        startBlock(notOne);
        builder_.condBr(builder_.compare(Op::Lt, wideT, lead, constant(0xE0)), two, notTwo);
        startBlock(two); // 110xxxxx 10xxxxxx
        builder_.assignTo(builder_.bitOr(wideT,
                                         builder_.shiftLeft(wideT,
                                                            builder_.bitAnd(wideT, lead,
                                                                            constant(0x1F)),
                                                            constant(6)),
                                         continuation(1, 0)),
                          current);
        builder_.assignTo(builder_.copy(longT, longConstant(2)), width);
        builder_.br(decoded);
        startBlock(notTwo);
        builder_.condBr(builder_.compare(Op::Lt, wideT, lead, constant(0xF0)), three,
                          compilerMutation() == 118 ? three : four); // mutation 118: no 4-byte branch
        startBlock(three); // 1110xxxx 10xxxxxx 10xxxxxx
        // mutation 116: a 3-byte sequence takes its lead bits with the 2-byte mask
        uint64_t threeMask = compilerMutation() == 116 ? 0x1F : 0x0F;
        builder_.assignTo(
            builder_.bitOr(wideT,
                           builder_.bitOr(wideT,
                                          builder_.shiftLeft(wideT,
                                                             builder_.bitAnd(wideT, lead,
                                                                             constant(threeMask)),
                                                             constant(12)),
                                          continuation(1, 6)),
                           continuation(2, 0)),
            current);
        builder_.assignTo(builder_.copy(longT, longConstant(3)), width);
        builder_.br(decoded);
        startBlock(four); // 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx
        builder_.assignTo(
            builder_.bitOr(
                wideT,
                builder_.bitOr(
                    wideT,
                    builder_.bitOr(wideT,
                                   builder_.shiftLeft(wideT,
                                                      builder_.bitAnd(wideT, lead, constant(0x07)),
                                                      constant(18)),
                                   continuation(1, 12)),
                    continuation(2, 6)),
                continuation(3, 0)),
            current);
        builder_.assignTo(builder_.copy(longT, longConstant(4)), width);
        builder_.br(decoded);
        startBlock(decoded);
        item = current;
    }
    loops_.push_back({end, step, scopes_.size()});
    pushScope();
    hir::Var *variable = declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    storeIntoVariable(variable, {item, Own::Plain, element}, true);
    scopes_.back().names[std::string(node.text)] = {variable, element};
    emitBlock(*node.children[2], false);
    popScope();
    if (!terminated_)
        builder_.br(step);
    loops_.pop_back();
    startBlock(step);
    builder_.assignTo(builder_.add(longT, index, width), index);
    builder_.br(condition);
    startBlock(end);
    popScope();
}

// A panic raised by the frontend's own checks: rt_panic_at(file, code, line, column).
void HirEmitter::emitPanic(const SyntaxNode &at, int code) {
    hir::Type *intT = hirType(Ty::Int);
    hir::Function *panic = externFunction("rt_panic_at", builder_.voidType(),
                                          {builder_.stringType(), intT, intT, intT});
    const frontend::SourceFile &file = fileOf(at);
    frontend::LineColumn position = file.lineColumn(at.span.begin);
    builder_.call(panic, {builder_.stringConst(file.name()), builder_.constSigned(intT, code),
                          builder_.constSigned(intT, static_cast<int64_t>(position.line)),
                          builder_.constSigned(intT, static_cast<int64_t>(position.column))});
    builder_.unreachable();
    terminated_ = true;
}

// `s.length` counts Unicode code points: every byte that is not a UTF-8 continuation byte
// (10xxxxxx) starts one. One helper function per module, emitted after the user functions.
hir::Function *HirEmitter::codePointCounter() {
    if (codePointCounter_ == nullptr)
        codePointCounter_ = builder_.declareFunction("sqt.builtin.codepoints", hirType(Ty::Long),
                                                     {builder_.stringType()}, {"text"});
    return codePointCounter_;
}

void HirEmitter::emitCodePointCounter() {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *byteT = hirType(Ty::Byte);
    builder_.beginFunction(codePointCounter_);
    builder_.clearCurrentLocation();
    hir::Value *text = codePointCounter_->params[0].get();
    hir::Var *index = builder_.declareVariable(longT, "i", builder_.constSigned(longT, 0));
    hir::Var *count = builder_.declareVariable(longT, "count", builder_.constSigned(longT, 0));
    hir::Var *length = builder_.declareVariable(longT, "length", builder_.constSigned(longT, 0));
    builder_.assignTo(builder_.stringLen(text), length);
    hir::Block *condition = builder_.declareBlock("cond");
    hir::Block *body = builder_.declareBlock("body");
    hir::Block *end = builder_.declareBlock("end");
    builder_.br(condition);
    builder_.placeBlock(condition);
    builder_.setInsertionBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, length), body, end);
    builder_.placeBlock(body);
    builder_.setInsertionBlock(body);
    hir::Value *byte = builder_.stringGet(text, index);
    hir::Value *top = builder_.bitAnd(byteT, byte, builder_.constInt(byteT, 0xC0));
    hir::Value *continuation = builder_.compare(Op::Eq, byteT, top, builder_.constInt(byteT, 0x80));
    hir::Value *step = builder_.select(longT, continuation, builder_.constSigned(longT, 0),
                                       builder_.constSigned(longT, 1));
    builder_.assignTo(builder_.add(longT, count, step), count);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    builder_.br(condition);
    builder_.placeBlock(end);
    builder_.setInsertionBlock(end);
    builder_.ret(count);
    builder_.endFunction();
}

} // namespace saqut::compiler
