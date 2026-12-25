// ForEachEmitter: see ForEachEmitter.h.
#include "compiler/emit/ForEachEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/OptionalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/StringLoopEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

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

void ForEachEmitter::emitForEach(const SyntaxNode &node) {
    FlowEmitter::PollScope pollScope(flow_, *node.children[2]);
    if (program_.channelLoops.count(&node) != 0) {
        emitChannelForEach(node);
        return;
    }
    if (program_.classLoops.count(&node) != 0) {
        emitClassForEach(node);
        return;
    }
    const SyntaxNode *bytesOf = bytesSubject(*node.children[1]);
    if (bytesOf != nullptr || context_.typeOf(*node.children[1]) == Ty::String) {
        stringLoops_.emitStringForEach(node);
        return;
    }
    scopes_.pushScope();
    Ty arrayType = context_.typeOf(*node.children[1]);
    Ty element = arrayType.element();
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *elementT = types_.hirType(element);
    hir::Var *array = holdSequence(*node.children[1], arrayType);
    hir::Value *first = builder_.optUnwrap(types_.hirType(arrayType), array);
    hir::Var *length = builder_.declareVariable(longT, context_.uniqueName("each.length"),
                                                builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(length);
    builder_.assignTo(builder_.arrayLen(elementT, first), length);
    if (usesForeachIndex(
            *node.children[2])) // one range check of the length: every index below it fits an int
                                // (the optimizer then drops the per-index checks)
        builder_.conv(longT, length, types_.hirType(Ty::Int));
    hir::Var *index = builder_.declareVariable(longT, context_.uniqueName("each.i"),
                                               builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(index);
    if (compilerMutation() != 45) // mutation 45: a nested for-each does not restart at 0
        builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    hir::Block *condition = builder_.declareBlock(context_.uniqueName("each.cond"));
    hir::Block *changed = builder_.declareBlock(context_.uniqueName("each.changed"));
    hir::Block *check = builder_.declareBlock(context_.uniqueName("each.check"));
    hir::Block *body = builder_.declareBlock(context_.uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(context_.uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("each.end"));
    FlowEmitter::Chunks chunks = flow_.beginChunks(index, length, end);
    if (chunks.active && usesForeachIndex(*node.children[2])) {
        // the end of a chunk passes through one checked i32 round trip per chunk: below it every
        // index fits an int
        hir::Type *intTy = types_.hirType(Ty::Int);
        builder_.assignTo(builder_.conv(intTy, builder_.conv(longT, chunks.limit, intTy), longT),
                          chunks.limit);
    }
    checkRound(node, arrayType, array, length, index, chunks, body, end, condition, changed, check);
    flow_.startBlock(body);
    state_.loops.push_back({end, step, state_.scopes.size()});
    state_.eachIndices.push_back(index);
    emitRound(node, arrayType, array, index);
    if (!state_.terminated)
        builder_.br(step);
    state_.eachIndices.pop_back();
    state_.loops.pop_back();
    flow_.startBlock(step);
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    if (!chunks.active)
        flow_.emitSafepoint();
    builder_.br(condition);
    flow_.finishChunks(chunks, index, length, end);
    flow_.startBlock(end);
    scopes_.popScope();
}

// The array lives in a local of the loop's scope until the loop ends.
hir::Var *ForEachEmitter::holdSequence(const SyntaxNode &source, Ty arrayType) {
    Val sequence = expressions_.emitExpression(source);
    hir::Var *array = locals_.declareLocal(arrayType, "each");
    builder_.markVariableArtificial(array);
    locals_.storeIntoVariable(array, sequence, true);
    locals_.keepReference(array, arrayType, locals_.declaredType(source));
    return array;
}

// The loop condition: the length is unchanged and the index is below the end of the chunk.
void ForEachEmitter::checkRound(const SyntaxNode &node, Ty arrayType, hir::Var *array,
                                hir::Var *length, hir::Var *index,
                                const FlowEmitter::Chunks &chunks, hir::Block *body,
                                hir::Block *end, hir::Block *condition, hir::Block *changed,
                                hir::Block *check) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *elementT = types_.hirType(arrayType.element());
    builder_.br(condition);
    flow_.startBlock(condition);
    hir::Value *current =
        builder_.arrayLen(elementT, builder_.optUnwrap(types_.hirType(arrayType), array));
    hir::Value *same = builder_.compare(Op::Eq, longT, current, length);
    if (compilerMutation() == 44) // mutation 44: a length change is not detected
        same = builder_.constBool(true);
    builder_.condBr(same, check, changed);
    flow_.startBlock(changed);
    callSites_.emitPanic(node, 9,
                         state_.siteFile != nullptr); // PANIC_LENGTH_CHANGED (src/runtime/rt.h)
    flow_.startBlock(check);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, flow_.chunkBound(chunks, length)), body,
                    chunks.active ? chunks.done : end);
}

// One round: the loop variable in a scope of its own, then the body.
void ForEachEmitter::emitRound(const SyntaxNode &node, Ty arrayType, hir::Var *array,
                               hir::Var *index) {
    Ty element = arrayType.element();
    hir::Type *elementT = types_.hirType(element);
    scopes_.pushScope();
    hir::Value *item = builder_.arrayGetUnchecked(
        elementT, builder_.optUnwrap(types_.hirType(arrayType), array), index);
    hir::Var *variable = locals_.declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    locals_.storeIntoVariable(
        variable, {item, isReferenceTy(element) ? Own::Borrowed : Own::Plain, element}, true);
    state_.scopes.back().names[std::string(node.text)] = {variable, element};
    Ty whole = locals_.declaredType(*node.children[1]);
    locals_.keepReference(variable, element,
                          whole.isShared() ? Ty::sharedOf(whole.element()) : whole.element());
    cells_.boxLoopVariable(node, element);
    statements_.emitBlock(*node.children[2], false);
    scopes_.popScope();
}

void ForEachEmitter::emitChannelForEach(const SyntaxNode &node) {
    scopes_.pushScope();
    Ty channelType = context_.concrete(context_.typeOf(*node.children[1]));
    Ty element = channelType.parameters()[0];
    Ty optional = Ty::optionalOf(element);
    FunctionInfo &receive = *program_.channelLoops.at(&node);
    Val sequence = expressions_.emitExpression(*node.children[1]);
    hir::Var *channel = locals_.declareLocal(channelType, "each.channel");
    builder_.markVariableArtificial(channel);
    locals_.storeIntoVariable(channel, sequence, true);
    locals_.keepReference(channel, channelType);
    // the elements keep their `shared` marks only in the declared type of the channel
    Ty carried = locals_.declaredType(*node.children[1]).parameters()[0];
    hir::Var *next = locals_.declareLocal(optional, "each.next");
    builder_.markVariableArtificial(next);
    locals_.keepReference(next, optional, Ty::optionalOf(carried));
    hir::Block *condition = builder_.declareBlock(context_.uniqueName("each.cond"));
    hir::Block *body = builder_.declareBlock(context_.uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(context_.uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("each.end"));
    builder_.br(condition);
    flow_.startBlock(condition);
    context_.locate(node);
    Val handle = scopes_.readBinding({channel, channelType});
    hir::Value *received =
        builder_.call(functions_.methodFunction(receive, channelType), {handle.value});
    locals_.storeIntoVariable(
        next, {received, isReferenceTy(optional) ? Own::Owned : Own::Plain, optional}, false);
    builder_.condBr(optionals_.optionalHas(optional, next), body, end);
    flow_.startBlock(body);
    state_.loops.push_back({end, step, state_.scopes.size()});
    scopes_.pushScope();
    hir::Value *item = optionals_.optionalGet(optional, next);
    hir::Var *variable = locals_.declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    locals_.storeIntoVariable(
        variable, {item, isReferenceTy(element) ? Own::Borrowed : Own::Plain, element}, true);
    state_.scopes.back().names[std::string(node.text)] = {variable, element};
    locals_.keepReference(variable, element, carried);
    if (isReferenceTy(optional)) { // the loop variable is the only owner, so the body may move it
        hir::Var *old = counting_.aliasOf(optional, next, "received");
        builder_.assignTo(
            builder_.copy(types_.hirType(optional), optionals_.optionalNone(optional)), next);
        counting_.releaseValue({old, Own::Owned, optional});
    }
    cells_.boxLoopVariable(node, element);
    statements_.emitBlock(*node.children[2], false);
    scopes_.popScope();
    if (!state_.terminated)
        builder_.br(step);
    state_.loops.pop_back();
    flow_.startBlock(step);
    flow_.emitSafepoint();
    builder_.br(condition);
    flow_.startBlock(end);
    scopes_.popScope();
}

} // namespace saqut::compiler::emit
