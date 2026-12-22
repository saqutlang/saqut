// HIR generation: for-each over a string (DECISIONS.md K-76, K-77) and the UTF-8 step it shares
// with the `as uint[]` conversion. `for (const c : uint in s)` gives code points, `for (const b :
// byte in s.bytes())` bytes, `for (const c : string in s)` one-letter strings. A string cannot
// change, so there is no length check; the reads need no bounds check (K-77): the loop keeps 0 <= i
// < byteLength, and a lead byte that is not followed by all of its continuation bytes (a string may
// hold invalid UTF-8, L-3.11) still reads inside the block because every string carries a zero tail
// (docs/heavyir-lowering.md "String padding").
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"
#include "frontend/SyntaxTree.h"

namespace saqut::compiler {

using frontend::SyntaxNode;
using hir::Op;

// Decodes the UTF-8 sequence that starts at byte `index` of `text`: `current` gets the code point,
// `width` the number of bytes it took. The lead byte tells how many continuation bytes (10xxxxxx)
// follow; the continuation bytes are not checked. Leaves the insertion point in the join block.
void HirEmitter::emitUtf8Decode(hir::Value *text, hir::Var *index, hir::Var *width,
                                hir::Var *current) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *byteT = hirType(Ty::Byte);
    hir::Type *wideT = hirType(Ty::Uint);
    auto byteAt = [&](hir::Value *offset) {
        return builder_.stringGetUnchecked(text, builder_.addWrap(longT, index, offset));
    };
    auto widen = [&](hir::Value *byte) { return builder_.conv(byteT, byte, wideT); };
    auto constant = [&](uint64_t value) { return builder_.constInt(wideT, value); };
    auto longConstant = [&](int64_t value) { return builder_.constSigned(longT, value); };
    // values between blocks travel in variables
    hir::Var *lead =
        builder_.declareVariable(wideT, uniqueName("each.lead"), builder_.constInt(wideT, 0));
    builder_.markVariableArtificial(lead);
    builder_.assignTo(widen(byteAt(longConstant(0))), lead);
    auto continuation = [&](int64_t offset, uint64_t shift) {
        hir::Value *low =
            builder_.bitAnd(wideT, widen(byteAt(longConstant(offset))), constant(0x3F));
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
    builder_.assignTo(
        builder_.bitOr(
            wideT,
            builder_.shiftLeft(wideT, builder_.bitAnd(wideT, lead, constant(0x1F)), constant(6)),
            continuation(1, 0)),
        current);
    builder_.assignTo(builder_.copy(longT, longConstant(2)), width);
    builder_.br(decoded);
    startBlock(notTwo);
    builder_.condBr(builder_.compare(Op::Lt, wideT, lead, constant(0xF0)), three,
                    compilerMutation() == 118 ? three : four); // mutation 118: no 4-byte branch
    startBlock(three);                                         // 1110xxxx 10xxxxxx 10xxxxxx
    // mutation 116: a 3-byte sequence takes its lead bits with a 6-bit mask (the 2-byte mask 0x1F
    // would be the same here: bit 4 of a 3-byte lead is always 0)
    uint64_t threeMask = compilerMutation() == 116 ? 0x3F : 0x0F;
    builder_.assignTo(
        builder_.bitOr(wideT,
                       builder_.bitOr(wideT,
                                      builder_.shiftLeft(
                                          wideT, builder_.bitAnd(wideT, lead, constant(threeMask)),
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
            builder_.bitOr(wideT,
                           builder_.bitOr(wideT,
                                          builder_.shiftLeft(
                                              wideT, builder_.bitAnd(wideT, lead, constant(0x07)),
                                              constant(18)),
                                          continuation(1, 12)),
                           continuation(2, 6)),
            continuation(3, 0)),
        current);
    builder_.assignTo(builder_.copy(longT, longConstant(4)), width);
    builder_.br(decoded);
    startBlock(decoded);
}

void HirEmitter::emitStringForEach(const SyntaxNode &node) {
    PollScope pollScope(*this, *node.children[2]);
    const SyntaxNode *bytesOf = bytesSubject(*node.children[1]);
    bool bytes = bytesOf != nullptr;
    Ty element = bytes ? Ty::Byte : program_.stringLoopElements.at(&node);
    pushScope();
    hir::Type *longT = hirType(Ty::Long);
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
    Chunks chunks = beginChunks(index, length, end);
    builder_.br(condition);
    startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, chunkBound(chunks, length)), body,
                    chunks.active ? chunks.done : end);
    startBlock(body);
    hir::Value *item = nullptr;
    Own itemOwnership = Own::Plain;
    if (bytes) {
        item = builder_.stringGetUnchecked(text, index);
    } else {
        emitUtf8Decode(text, index, width, current);
        item = current;
        if (element ==
            Ty::String) { // a new one-letter string every round: the loop variable owns it
            item = emitStringSlice(text, index, width);
            itemOwnership = Own::Owned;
        }
    }
    state_.loops.push_back({end, step, state_.scopes.size()});
    pushScope();
    hir::Var *variable = declareLocal(element, std::string(node.text));
    builder_.setVariableDebugName(variable, std::string(node.text));
    storeIntoVariable(variable, {item, itemOwnership, element}, true);
    state_.scopes.back().names[std::string(node.text)] = {variable, element};
    // mutation 123: the one-letter string of a round is never released (leaks)
    if (compilerMutation() != 123)
        keepReference(variable, element);
    boxLoopVariable(node, element);
    emitBlock(*node.children[2], false);
    popScope();
    if (!state_.terminated)
        builder_.br(step);
    state_.loops.pop_back();
    startBlock(step);
    builder_.assignTo(
        builder_.addWrap(longT, index, bytes ? builder_.constSigned(longT, 1) : width), index);
    if (!chunks.active)
        emitSafepoint();
    builder_.br(condition);
    finishChunks(chunks, index, length, end);
    startBlock(end);
    popScope();
}

} // namespace saqut::compiler
