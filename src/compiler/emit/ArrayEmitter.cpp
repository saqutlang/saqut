// ArrayEmitter: see ArrayEmitter.h.
#include "compiler/emit/ArrayEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

Val ArrayEmitter::emitArrayLiteral(const SyntaxNode &node) {
    std::vector<const SyntaxNode *> items(node.children.begin(), node.children.end());
    std::vector<Val> values = expressions_.emitOperands(items);
    context_.locate(node);
    return arrayOf(values, context_.typeOf(node));
}

// A new array holding `values` (already evaluated): an owned value moves in, a borrowed one is
// retained.
Val ArrayEmitter::arrayOf(const std::vector<Val> &values, Ty type) {
    Ty element = type.element();
    hir::Type *elementT = types_.hirType(element);
    hir::Value *count =
        builder_.constSigned(types_.hirType(Ty::Long), static_cast<int64_t>(values.size()));
    hir::Instruction *array = builder_.arrayNew(elementT, count);
    for (Val value : values) {
        value = conversions_.convertTo(value, element);
        if (value.own == Own::Borrowed)
            counting_.retainValue(value); // rule 6: the array keeps its own count
        builder_.arrayPush(elementT, array, value.value);
    }
    return {array, Own::Owned, type};
}

// `a[i]`: a borrowed element. Rule 10: when the base is an owned temporary (`make()[0]`) the
// element is retained before the base is released (rule 3).
Val ArrayEmitter::emitIndex(const SyntaxNode &node) {
    std::vector<Val> operands = expressions_.emitOperands({node.children[0], node.children[1]});
    context_.locate(node);
    Ty element = context_.typeOf(node);
    const Val &base = operands[0];
    hir::Instruction *value =
        builder_.arrayGet(types_.hirType(element), base.value, flow_.toIndex(operands[1].value));
    bool reference = isReferenceTy(element);
    Val result{value, reference ? Own::Borrowed : Own::Plain, element, reference};
    if (base.own == Own::Owned) {
        if (reference && compilerMutation() != 42) { // mutation 42: rule 10 is skipped
            counting_.retainValue(result);
            result.own = Own::Owned;
            result.fromContainer = false;
        }
        counting_.releaseValue(base);
    }
    return result;
}

// `T.create(n)`: n zero values (`array_new_zero`), or n empty strings; `T.create(n, v)`: n times
// v. A negative n panics in `array_new` (invalid array capacity).
Val ArrayEmitter::emitTypeCreate(const SyntaxNode &node) {
    Ty type = context_.typeOf(node);
    Ty element = type.element();
    hir::Type *elementT = types_.hirType(element);
    hir::Type *longT = types_.hirType(Ty::Long);
    std::vector<const SyntaxNode *> argumentNodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = expressions_.emitOperands(argumentNodes);
    context_.locate(node);
    hir::Value *requested = flow_.toIndex(arguments[0].value);
    if (arguments.size() == 1 && element != Ty::String)
        return {builder_.arrayNewZero(elementT, requested), Own::Owned, type};
    // the count is read again in the loop's condition block: it lives in a $variable
    hir::Var *count = builder_.declareVariable(longT, context_.uniqueName("create.n"),
                                               builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(count);
    builder_.assignTo(static_cast<hir::Instruction *>(requested), count);
    Val fill = arguments.size() == 2 ? arguments[1]
                                     : Val{builder_.stringConst(""), Own::Borrowed, Ty::String};
    hir::Var *array = locals_.declareLocal(type, "create");
    builder_.markVariableArtificial(array);
    builder_.assignTo(builder_.optSome(types_.hirType(type), builder_.arrayNew(elementT, count)),
                      array);
    hir::Var *index = builder_.declareVariable(longT, context_.uniqueName("create.i"),
                                               builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(index);
    // the initial value is set once per function call; a loop around this needs a fresh 0
    builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    Val kept = fill.value->vkind == hir::ValueKind::Inst ? counting_.spill(fill) : fill;
    hir::Block *condition = builder_.declareBlock(context_.uniqueName("create.cond"));
    hir::Block *body = builder_.declareBlock(context_.uniqueName("create.body"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("create.end"));
    FlowEmitter::Chunks chunks = flow_.beginChunks(index, count, end);
    builder_.br(condition);
    flow_.startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, flow_.chunkBound(chunks, count)), body,
                    chunks.active ? chunks.done : end);
    flow_.startBlock(body);
    hir::Value *value = kept.value;
    if (value->vkind == hir::ValueKind::Var && state_.boxed.count(static_cast<hir::Var *>(value)))
        value = builder_.optUnwrap(elementT, value);
    counting_.retainValue({value, Own::Borrowed, element}); // every element keeps its own count
    builder_.arrayPush(elementT, builder_.optUnwrap(types_.hirType(type), array), value);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    if (!chunks.active)
        flow_.emitSafepoint();
    builder_.br(condition);
    flow_.finishChunks(chunks, index, count, end);
    flow_.startBlock(end);
    hir::Value *result = builder_.optUnwrap(types_.hirType(type), array);
    if (kept.own == Own::Owned) {
        hir::Value *fillValue = kept.value;
        if (fillValue->vkind == hir::ValueKind::Var &&
            state_.boxed.count(static_cast<hir::Var *>(fillValue)))
            fillValue = builder_.optUnwrap(elementT, fillValue);
        counting_.releaseValue({fillValue, Own::Owned, element});
    }
    return {result, Own::Owned, type};
}

// `a[i] = v` and `a[i] op= v`. Rule 4: the old element is read, the new one written, then the old
// one released (`a[0] = a[0]` keeps working: the new value was retained first).
void ArrayEmitter::emitIndexAssignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    Ty element = context_.typeOf(target);
    std::function<Val(const std::vector<Val> &)> readTarget;
    if (node.text != "=" && expressions_.assignsTarget(*node.children[1], target))
        readTarget = [&](const std::vector<Val> &held) {
            hir::Value *item = builder_.arrayGet(types_.hirType(element), held[0].value,
                                                 flow_.toIndex(held[1].value));
            bool reference = isReferenceTy(element);
            return Val{item, reference ? Own::Borrowed : Own::Plain, element, reference};
        };
    std::vector<Val> operands = expressions_.emitOperands(
        {target.children[0], target.children[1], node.children[1]}, readTarget);
    context_.locate(node);
    hir::Type *elementT = types_.hirType(element);
    const Val &array = operands[0];
    hir::Value *index = flow_.toIndex(operands[1].value);
    Val value = conversions_.convertTo(operands.back(), element);
    if (node.text != "=") {
        std::string op(node.text.substr(0, node.text.size() - 1));
        Val current = readTarget
                          ? operands[2]
                          : Val{builder_.arrayGet(elementT, array.value, index),
                                isReferenceTy(element) ? Own::Borrowed : Own::Plain, element};
        Val combined = operators_.applyBinary(op, element, current, value);
        counting_.releaseIfOwned(value);
        counting_.releaseIfOwned(current);
        value = combined;
    }
    if (!isReferenceTy(element)) {
        builder_.arraySet(elementT, array.value, index, value.value);
        counting_.releaseIfOwned(array);
        return;
    }
    if (value.own == Own::Borrowed)
        counting_.retainValue(value); // rule 6
    hir::Instruction *old = builder_.arrayGet(elementT, array.value, index);
    if (state_.lockDepth > 0)
        value = lockGuard_.enterProtected(array, {value.value, Own::Owned, element});
    builder_.arraySet(elementT, array.value, index, value.value);
    if (compilerMutation() != 39) // mutation 39: rule 4, the old element leaks
        counting_.releaseValue({old, Own::Owned, element});
    counting_.releaseIfOwned(array);
}

} // namespace saqut::compiler::emit
