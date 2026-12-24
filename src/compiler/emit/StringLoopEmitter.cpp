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

// The byte `offset` bytes behind `index`. The caller reads it only when every byte before it from
// `index` on is inside the text, so it is at worst the zero that follows the text.
hir::Value *StringLoopEmitter::byteBehind(hir::Value *text, hir::Var *index, int offset) {
    hir::Type *longT = types_.hirType(Ty::Long);
    return builder_.stringGetUnchecked(
        text, builder_.addWrap(longT, index, builder_.constSigned(longT, offset)));
}

// The letter that starts at byte `index` of `text`: `current` gets the code point, `width` the
// number of bytes. Decided here: an ASCII byte with no continuation byte behind it (in a text with
// a letter for every byte there is no need to look) and a well-formed letter of 2 or 3 bytes. Every
// other letter, and every doubt, is read by the runtime. Leaves the insertion point in the join
// block.
void StringLoopEmitter::emitLetter(hir::Value *text, hir::Var *index, hir::Var *everyByteStarts,
                                   hir::Var *width, hir::Var *current) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *byteT = types_.hirType(Ty::Byte);
    hir::Type *wideT = types_.hirType(Ty::Uint);
    hir::Block *low = builder_.declareBlock(context_.uniqueName("each.letter.low"));
    hir::Block *look = builder_.declareBlock(context_.uniqueName("each.letter.look"));
    hir::Block *one = builder_.declareBlock(context_.uniqueName("each.letter.ascii"));
    hir::Block *high = builder_.declareBlock(context_.uniqueName("each.letter.high"));
    hir::Block *other = builder_.declareBlock(context_.uniqueName("each.letter.other"));
    hir::Block *done = builder_.declareBlock(context_.uniqueName("each.letter.done"));
    builder_.condBr(
        builder_.compare(Op::Lt, byteT, byteBehind(text, index, 0), builder_.constInt(byteT, 0x80)),
        low, high);
    flow_.startBlock(low);
    builder_.condBr(everyByteStarts, one, look);
    flow_.startBlock(look);
    builder_.condBr(isContinuationByte(byteBehind(text, index, 1)), other, one);
    flow_.startBlock(one);
    builder_.assignTo(builder_.conv(byteT, byteBehind(text, index, 0), wideT), current);
    builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 1)), width);
    builder_.br(done);
    flow_.startBlock(high);
    emitWellFormed(text, index, width, current, other, done);
    flow_.startBlock(other);
    hir::Function *letterAt =
        externs_.externFunction("rt_string_letter", longT, {types_.hirType(Ty::String), longT});
    hir::Value *letter = builder_.call(letterAt, {text, index});
    builder_.assignTo(builder_.convWrap(longT, letter, wideT), current); // the low 32 bits
    builder_.assignTo(builder_.shiftRight(longT, letter, builder_.constSigned(longT, 32)), width);
    builder_.br(done);
    flow_.startBlock(done);
}

// The well-formed letters of 2 and 3 bytes (RFC 3629), with a lead byte of 0x80 or more at `index`.
// Branches to `done` with the letter, or to `other` when it is not certainly one of them.
void StringLoopEmitter::emitWellFormed(hir::Value *text, hir::Var *index, hir::Var *width,
                                       hir::Var *current, hir::Block *other, hir::Block *done) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *byteT = types_.hirType(Ty::Byte);
    hir::Type *wideT = types_.hirType(Ty::Uint);
    auto block = [&](const char *name) { return builder_.declareBlock(context_.uniqueName(name)); };
    auto wide = [&](uint64_t value) { return builder_.constInt(wideT, value); };
    // the bits `mask` of the byte at `offset`, moved up by `shift`
    auto bits = [&](int offset, uint64_t mask, uint64_t shift) {
        hir::Value *byte = builder_.conv(byteT, byteBehind(text, index, offset), wideT);
        return builder_.shiftLeft(wideT, builder_.bitAnd(wideT, byte, wide(mask)), wide(shift));
    };
    auto leadBelow = [&](uint64_t value) {
        return builder_.compare(Op::Lt, byteT, byteBehind(text, index, 0),
                                builder_.constInt(byteT, value));
    };
    auto finish = [&](int64_t bytes) {
        builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, bytes)), width);
        builder_.br(done);
    };
    // goes on in a new block when the byte at `offset` is (or is not) a continuation byte
    auto require = [&](int offset, bool continuation) {
        hir::Block *next = block("each.letter.next");
        hir::Value *is = isContinuationByte(byteBehind(text, index, offset));
        builder_.condBr(is, continuation ? next : other, continuation ? other : next);
        flow_.startBlock(next);
    };

    hir::Block *lead2 = block("each.letter.lead2");
    hir::Block *two = block("each.letter.two");
    hir::Block *above = block("each.letter.above");
    hir::Block *three = block("each.letter.three");
    builder_.condBr(leadBelow(0xC2), other, lead2); // a stray continuation byte, C0 or C1
    flow_.startBlock(lead2);
    builder_.condBr(leadBelow(0xE0), two, above);

    flow_.startBlock(two); // 110xxxxx 10xxxxxx
    require(1, true);
    // mutation 890: a continuation byte too many behind a 2-byte letter is not looked for
    if (compilerMutation() != 890)
        require(2, false);
    builder_.assignTo(builder_.bitOr(wideT, bits(0, 0x1F, 6), bits(1, 0x3F, 0)), current);
    finish(2);

    flow_.startBlock(above);
    builder_.condBr(leadBelow(0xF0), three, other);
    flow_.startBlock(three); // 1110xxxx 10xxxxxx 10xxxxxx
    require(1, true);
    require(2, true);
    require(3, false);
    // mutation 116: a 3-byte sequence takes its lead bits with a 6-bit mask (the 2-byte mask 0x1F
    // would be the same here: bit 4 of a 3-byte lead is always 0)
    uint64_t leadMask = compilerMutation() == 116 ? 0x3F : 0x0F;
    builder_.assignTo(builder_.bitOr(wideT,
                                     builder_.bitOr(wideT, bits(0, leadMask, 12), bits(1, 0x3F, 6)),
                                     bits(2, 0x3F, 0)),
                      current);
    hir::Block *longEnough = block("each.letter.long");
    hir::Block *scalar = block("each.letter.scalar");
    builder_.condBr(builder_.compare(Op::Lt, wideT, current, wide(0x800)), other, longEnough);
    flow_.startBlock(longEnough);
    hir::Value *high = builder_.bitAnd(wideT, current, wide(0xF800));
    // mutation 891: a surrogate is taken for a letter
    builder_.condBr(builder_.compare(Op::Eq, wideT, high, wide(0xD800)),
                    compilerMutation() == 891 ? scalar : other, scalar);
    flow_.startBlock(scalar);
    finish(3);
}

} // namespace saqut::compiler::emit
