// StringLoopEmitter: see StringLoopEmitter.h.
#include "compiler/emit/StringLoopEmitter.h"
#include "compiler/emit/CellEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/ExternEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StatementEmitter.h"
#include "compiler/emit/StringEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

void StringLoopEmitter::emitStringForEach(const SyntaxNode &node) {
    FlowEmitter::PollScope pollScope(flow_, *node.children[2]);
    const SyntaxNode *bytesOf = bytesSubject(*node.children[1]);
    bool bytes = bytesOf != nullptr;
    Ty element = bytes ? Ty::Byte : program_.stringLoopElements.at(&node);
    scopes_.pushScope();
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *wideT = types_.hirType(Ty::Uint);
    hir::Var *text = holdText(bytes ? *bytesOf : *node.children[1]);
    hir::Var *length = builder_.declareVariable(longT, context_.uniqueName("each.length"),
                                                builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(length);
    builder_.assignTo(builder_.stringLen(text), length);
    hir::Var *everyByteStarts = builder_.declareVariable(
        builder_.boolType(), context_.uniqueName("each.plain"), builder_.constBool(false));
    builder_.markVariableArtificial(everyByteStarts);
    if (!bytes)
        emitLoopEntry(text, length, everyByteStarts);
    hir::Var *index = builder_.declareVariable(longT, context_.uniqueName("each.i"),
                                               builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(index);
    if (compilerMutation() != 117) // mutation 117: a nested string for-each does not restart at 0
        builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    hir::Var *width = builder_.declareVariable(longT, context_.uniqueName("each.width"),
                                               builder_.constSigned(longT, 1));
    builder_.markVariableArtificial(width);
    hir::Var *current = builder_.declareVariable(wideT, context_.uniqueName("each.cp"),
                                                 builder_.constInt(wideT, 0));
    builder_.markVariableArtificial(current);
    hir::Block *condition = builder_.declareBlock(context_.uniqueName("each.cond"));
    hir::Block *body = builder_.declareBlock(context_.uniqueName("each.body"));
    hir::Block *step = builder_.declareBlock(context_.uniqueName("each.step"));
    hir::Block *end = builder_.declareBlock(context_.uniqueName("each.end"));
    FlowEmitter::Chunks chunks = flow_.beginChunks(index, length, end);
    builder_.br(condition);
    flow_.startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, flow_.chunkBound(chunks, length)), body,
                    chunks.active ? chunks.done : end);
    flow_.startBlock(body);
    hir::Value *item = nullptr;
    Own itemOwnership = Own::Plain;
    if (bytes) {
        item = builder_.stringGetUnchecked(text, index);
    } else {
        emitLetter(text, index, everyByteStarts, width, current);
        item = current;
        if (element ==
            Ty::String) { // a new one-letter string every round: the loop variable owns it
            item = strings_.emitStringSlice(text, index, width);
            itemOwnership = Own::Owned;
        }
    }
    state_.loops.push_back({end, step, state_.scopes.size()});
    emitRound(node, element, item, itemOwnership);
    if (!state_.terminated)
        builder_.br(step);
    state_.loops.pop_back();
    flow_.startBlock(step);
    builder_.assignTo(
        builder_.addWrap(longT, index, bytes ? builder_.constSigned(longT, 1) : width), index);
    if (!chunks.active)
        flow_.emitSafepoint();
    builder_.br(condition);
    flow_.finishChunks(chunks, index, length, end);
    flow_.startBlock(end);
    scopes_.popScope();
}

// The string lives in a local of the loop's scope until the loop ends.
hir::Var *StringLoopEmitter::holdText(const SyntaxNode &source) {
    Val sequence = expressions_.emitExpression(source);
    hir::Var *text = locals_.declareLocal(Ty::String, "each");
    builder_.markVariableArtificial(text);
    locals_.storeIntoVariable(text, sequence, true);
    locals_.keepReference(text, Ty::String);
    return text;
}

// One round: the loop variable in a scope of its own, then the body.
void StringLoopEmitter::emitRound(const SyntaxNode &node, Ty element, hir::Value *item,
                                  Own itemOwnership) {
    scopes_.pushScope();
    hir::Var *variable = locals_.declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    locals_.storeIntoVariable(variable, {item, itemOwnership, element}, true);
    state_.scopes.back().names[std::string(node.text)] = {variable, element};
    // mutation 123: the one-letter string of a round is never released (leaks)
    if (compilerMutation() != 123)
        locals_.keepReference(variable, element);
    cells_.boxLoopVariable(node, element);
    statements_.emitBlock(*node.children[2], false);
    scopes_.popScope();
}

hir::Value *StringLoopEmitter::isContinuationByte(hir::Value *byte) { // 10xxxxxx
    hir::Type *byteT = types_.hirType(Ty::Byte);
    hir::Value *high = builder_.bitAnd(byteT, byte, builder_.constInt(byteT, 0xC0));
    return builder_.compare(Op::Eq, byteT, high, builder_.constInt(byteT, 0x80));
}

void StringLoopEmitter::emitLoopEntry(hir::Value *text, hir::Var *length,
                                      hir::Var *everyByteStarts) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Block *ask = builder_.declareBlock(context_.uniqueName("each.ask"));
    hir::Block *cut = builder_.declareBlock(context_.uniqueName("each.cut"));
    hir::Block *ready = builder_.declareBlock(context_.uniqueName("each.ready"));
    // a header that already has the count of an ASCII text needs no call
    builder_.assignTo(builder_.compare(Op::Eq, longT, builder_.stringLetters(text), length),
                      everyByteStarts);
    builder_.condBr(everyByteStarts, ready, ask);
    flow_.startBlock(ask);
    hir::Function *entry =
        externs_.externFunction("rt_string_loop_entry", longT, {types_.hirType(Ty::String)});
    hir::Var *stop = builder_.declareVariable(longT, context_.uniqueName("each.stop"),
                                              builder_.constSigned(longT, 0));
    builder_.markVariableArtificial(stop);
    builder_.assignTo(builder_.call(entry, {text}), stop);
    builder_.assignTo(builder_.compare(Op::Lt, longT, stop, builder_.constSigned(longT, 0)),
                      everyByteStarts);
    builder_.condBr(everyByteStarts, ready, cut);
    flow_.startBlock(cut);
    builder_.assignTo(builder_.copy(longT, stop), length);
    builder_.br(ready);
    flow_.startBlock(ready);
}

// The letter that starts at byte `index` of `text`: `current` gets the code point, `width` the
// number of bytes. An ASCII byte with no continuation byte behind it is decided here (in a text
// with a letter for every byte there is no need to look); every other letter is read by the
// runtime. Leaves the insertion point in the join block.
void StringLoopEmitter::emitLetter(hir::Value *text, hir::Var *index, hir::Var *everyByteStarts,
                                   hir::Var *width, hir::Var *current) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *byteT = types_.hirType(Ty::Byte);
    hir::Type *wideT = types_.hirType(Ty::Uint);
    hir::Block *low = builder_.declareBlock(context_.uniqueName("each.letter.low"));
    hir::Block *one = builder_.declareBlock(context_.uniqueName("each.letter.ascii"));
    hir::Block *other = builder_.declareBlock(context_.uniqueName("each.letter.other"));
    hir::Block *done = builder_.declareBlock(context_.uniqueName("each.letter.done"));
    hir::Value *lead = builder_.stringGetUnchecked(text, index);
    builder_.condBr(builder_.compare(Op::Lt, byteT, lead, builder_.constInt(byteT, 0x80)), low,
                    other);
    hir::Block *look = builder_.declareBlock(context_.uniqueName("each.letter.look"));
    flow_.startBlock(low);
    builder_.condBr(everyByteStarts, one, look);
    flow_.startBlock(look);
    hir::Value *next = builder_.stringGetUnchecked(
        text, builder_.addWrap(longT, index, builder_.constSigned(longT, 1)));
    builder_.condBr(isContinuationByte(next), other, one);
    flow_.startBlock(one);
    builder_.assignTo(builder_.conv(byteT, builder_.stringGetUnchecked(text, index), wideT),
                      current);
    builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 1)), width);
    builder_.br(done);
    flow_.startBlock(other);
    hir::Function *letterAt =
        externs_.externFunction("rt_string_letter", longT, {types_.hirType(Ty::String), longT});
    hir::Value *letter = builder_.call(letterAt, {text, index});
    builder_.assignTo(builder_.convWrap(longT, letter, wideT), current); // the low 32 bits
    builder_.assignTo(builder_.shiftRight(longT, letter, builder_.constSigned(longT, 32)), width);
    builder_.br(done);
    flow_.startBlock(done);
}

} // namespace saqut::compiler::emit
