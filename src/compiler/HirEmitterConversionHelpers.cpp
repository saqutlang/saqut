// HIR generation: the bodies of the `sqt.builtin.*` functions behind the string conversions of `as`
// (DECISIONS.md L-3.10-3.13, K-73, K-74). They are plain HIR loops over `string_get_unchecked`,
// `array_set_unchecked`, `string_new` and `string_set_unchecked`, so LLVM can inline them and turn
// the copy loops into memcpy. Parameters are borrowed; the result is owned (+1).
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using hir::Op;

hir::Function *HirEmitter::conversionHelper(ConversionHelper which) {
    auto found = conversionHelpers_.find(which);
    if (found != conversionHelpers_.end())
        return found->second;
    hir::Type *stringT = hirType(Ty::String);
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *ulongT = hirType(Ty::Ulong);
    hir::Function *function = nullptr;
    switch (which) {
    case ConversionHelper::StringToBytes:
        function = builder_.declareFunction("sqt.builtin.string_to_bytes",
                                            hirType(Ty::arrayOf(Ty::Byte)), {stringT}, {"text"});
        break;
    case ConversionHelper::StringToCodePoints:
        function = builder_.declareFunction("sqt.builtin.string_to_code_points",
                                            hirType(Ty::arrayOf(Ty::Uint)), {stringT}, {"text"});
        break;
    case ConversionHelper::BytesToString:
        function = builder_.declareFunction("sqt.builtin.bytes_to_string", stringT,
                                            {hirType(Ty::arrayOf(Ty::Byte))}, {"bytes"});
        break;
    case ConversionHelper::FormatInteger:
        function = builder_.declareFunction("sqt.builtin.format_integer", stringT,
                                            {ulongT, hirType(Ty::Bool), ulongT},
                                            {"magnitude", "negative", "radix"});
        break;
    case ConversionHelper::ParseInteger:
        function = builder_.declareFunction("sqt.builtin.parse_integer", ulongT,
                                            {stringT, ulongT, hirType(Ty::Byte)},
                                            {"text", "radix", "prefix"});
        break;
    case ConversionHelper::StringSlice:
        function = builder_.declareFunction("sqt.builtin.string_slice", stringT,
                                            {stringT, longT, longT}, {"text", "from", "count"});
        break;
    }
    conversionHelpers_[which] = function;
    // mutation 121: a global remembers the first result of `as byte[]` (shared instead of copied)
    if (which == ConversionHelper::StringToBytes && compilerMutation() == 121)
        builder_.declareGlobal("sqt.builtin.bytes_cache",
                               builder_.optType(hirType(Ty::arrayOf(Ty::Byte))));
    return function;
}

void HirEmitter::emitConversionHelpers() {
    // map order = enum order; the bodies request no other helper
    for (auto &[which, function] : conversionHelpers_) {
        builder_.beginFunction(function);
        builder_.clearCurrentLocation();
        switch (which) {
        case ConversionHelper::StringToBytes:
            emitStringToBytes(function);
            break;
        case ConversionHelper::StringToCodePoints:
            emitStringToCodePoints(function);
            break;
        case ConversionHelper::BytesToString:
            emitBytesToString(function);
            break;
        case ConversionHelper::FormatInteger:
            emitFormatIntegerHelper(function);
            break;
        case ConversionHelper::ParseInteger:
            emitParseIntegerHelper(function);
            break;
        case ConversionHelper::StringSlice:
            emitStringSlice(function);
            break;
        }
        builder_.endFunction();
    }
}

namespace {

// A counting loop `for (index = 0; index < limit; ...)` whose body the caller fills; the caller
// adds the increment itself (some loops step by more than one).
struct CountedLoop {
    hir::Block *condition;
    hir::Block *body;
    hir::Block *end;
};

} // namespace

// Starts `while (index < limit)`; the insertion point is in the body.
static CountedLoop beginLoop(HirEmitter &, hir::Builder &builder, hir::Type *longT,
                             hir::Value *index, hir::Value *limit, const std::string &tag) {
    CountedLoop loop{builder.declareBlock(tag + ".cond"), builder.declareBlock(tag + ".body"),
                     builder.declareBlock(tag + ".end")};
    builder.br(loop.condition);
    builder.placeBlock(loop.condition);
    builder.setInsertionBlock(loop.condition);
    builder.condBr(builder.compare(Op::Lt, longT, index, limit), loop.body, loop.end);
    builder.placeBlock(loop.body);
    builder.setInsertionBlock(loop.body);
    return loop;
}

static void endLoop(hir::Builder &builder, const CountedLoop &loop) {
    builder.br(loop.condition);
    builder.placeBlock(loop.end);
    builder.setInsertionBlock(loop.end);
}

// byte[] of a string: one owned array, filled by a plain byte copy loop.
void HirEmitter::emitStringToBytes(hir::Function *function) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *byteT = hirType(Ty::Byte);
    Ty arrayType = Ty::arrayOf(Ty::Byte);
    hir::Value *text = function->params[0].get();
    hir::GlobalVariable *cache = builder_.findGlobal("sqt.builtin.bytes_cache"); // mutation 121
    hir::Type *arrayT = hirType(arrayType); // the type inside the cache's opt
    if (cache != nullptr) {
        hir::Block *cached = builder_.declareBlock("cached");
        hir::Block *fresh = builder_.declareBlock("fresh");
        builder_.condBr(builder_.optIs(arrayT, builder_.globalLoad(cache)), cached, fresh);
        startBlock(cached);
        hir::Value *shared = builder_.optUnwrap(arrayT, builder_.globalLoad(cache));
        builder_.retain(arrayT, shared);
        builder_.ret(shared);
        startBlock(fresh);
    }
    hir::Var *length = builder_.declareVariable(longT, "length", builder_.constSigned(longT, 0));
    builder_.assignTo(builder_.stringLen(text), length);
    hir::Var *index = builder_.declareVariable(longT, "i", builder_.constSigned(longT, 0));
    hir::Var *out = declareLocal(arrayType, "out");
    storeIntoVariable(out, {builder_.arrayNewZero(byteT, length), Own::Owned, arrayType}, true);
    CountedLoop loop = beginLoop(*this, builder_, longT, index, length, "copy");
    builder_.arraySetUnchecked(byteT, builder_.optUnwrap(hirType(arrayType), out), index,
                               builder_.stringGetUnchecked(text, index));
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    endLoop(builder_, loop);
    if (cache != nullptr) {
        builder_.retain(arrayT, builder_.optUnwrap(arrayT, out));
        builder_.globalStore(cache, builder_.optSome(arrayT, builder_.optUnwrap(arrayT, out)));
    }
    builder_.ret(builder_.optUnwrap(hirType(arrayType), out));
}

// uint[] of a string: a first pass counts the sequences (the same decoder as the for-each, so the
// count is exactly the number of items the second pass writes, even for invalid UTF-8), a second
// pass fills the array.
void HirEmitter::emitStringToCodePoints(hir::Function *function) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *wideT = hirType(Ty::Uint);
    Ty arrayType = Ty::arrayOf(Ty::Uint);
    hir::Value *text = function->params[0].get();
    hir::Var *length = builder_.declareVariable(longT, "length", builder_.constSigned(longT, 0));
    builder_.assignTo(builder_.stringLen(text), length);
    hir::Var *index = builder_.declareVariable(longT, "i", builder_.constSigned(longT, 0));
    hir::Var *count = builder_.declareVariable(longT, "count", builder_.constSigned(longT, 0));
    hir::Var *width = builder_.declareVariable(longT, "width", builder_.constSigned(longT, 1));
    hir::Var *current = builder_.declareVariable(wideT, "cp", builder_.constInt(wideT, 0));
    CountedLoop first = beginLoop(*this, builder_, longT, index, length, "count");
    emitUtf8Decode(text, index, width, current);
    builder_.assignTo(builder_.add(longT, count, builder_.constSigned(longT, 1)), count);
    builder_.assignTo(builder_.add(longT, index, width), index);
    endLoop(builder_, first);
    hir::Var *out = declareLocal(arrayType, "out");
    storeIntoVariable(out, {builder_.arrayNewZero(wideT, count), Own::Owned, arrayType}, true);
    builder_.assignTo(builder_.copy(longT, builder_.constSigned(longT, 0)), index);
    hir::Var *slot = builder_.declareVariable(longT, "k", builder_.constSigned(longT, 0));
    CountedLoop second = beginLoop(*this, builder_, longT, index, length, "fill");
    emitUtf8Decode(text, index, width, current);
    builder_.arraySetUnchecked(wideT, builder_.optUnwrap(hirType(arrayType), out), slot, current);
    builder_.assignTo(builder_.add(longT, slot, builder_.constSigned(longT, 1)), slot);
    builder_.assignTo(builder_.add(longT, index, width), index);
    endLoop(builder_, second);
    builder_.ret(builder_.optUnwrap(hirType(arrayType), out));
}

// string of a byte[]: copies the bytes as they are (DECISIONS.md L-3.11: no validation).
void HirEmitter::emitBytesToString(hir::Function *function) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *byteT = hirType(Ty::Byte);
    hir::Type *stringT = hirType(Ty::String);
    hir::Value *bytes = function->params[0].get();
    hir::Var *length = builder_.declareVariable(longT, "length", builder_.constSigned(longT, 0));
    builder_.assignTo(builder_.arrayLen(byteT, bytes), length);
    hir::Var *index = builder_.declareVariable(longT, "i", builder_.constSigned(longT, 0));
    hir::Var *out = builder_.declareVariable(stringT, "out", builder_.constString(""));
    builder_.assignTo(builder_.copy(stringT, builder_.stringNew(length)), out);
    CountedLoop loop = beginLoop(*this, builder_, longT, index, length, "copy");
    builder_.stringSetUnchecked(out, index, builder_.arrayGetUnchecked(byteT, bytes, index));
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    endLoop(builder_, loop);
    builder_.ret(out);
}

// `count` bytes of `text` from `from` as a new string: one letter of a string for-each. The reads
// may run into the zero tail of an invalid UTF-8 string, never past it.
void HirEmitter::emitStringSlice(hir::Function *function) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *stringT = hirType(Ty::String);
    hir::Value *text = function->params[0].get();
    hir::Value *from = function->params[1].get();
    hir::Value *count = function->params[2].get();
    hir::Var *index = builder_.declareVariable(longT, "i", builder_.constSigned(longT, 0));
    hir::Var *out = builder_.declareVariable(stringT, "out", builder_.constString(""));
    builder_.assignTo(builder_.copy(stringT, builder_.stringNew(count)), out);
    CountedLoop loop = beginLoop(*this, builder_, longT, index, count, "copy");
    builder_.stringSetUnchecked(
        out, index, builder_.stringGetUnchecked(text, builder_.add(longT, from, index)));
    builder_.assignTo(builder_.add(longT, index, builder_.constSigned(longT, 1)), index);
    endLoop(builder_, loop);
    builder_.ret(out);
}

// Digits of `magnitude` in `radix`, most significant first, after a `-` when `negative`. Two loops:
// the first counts the digits, the second writes them from the end.
void HirEmitter::emitFormatIntegerHelper(hir::Function *function) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *ulongT = hirType(Ty::Ulong);
    hir::Type *byteT = hirType(Ty::Byte);
    hir::Type *stringT = hirType(Ty::String);
    hir::Value *magnitude = function->params[0].get();
    hir::Value *negative = function->params[1].get();
    hir::Value *radix = function->params[2].get();
    auto longConstant = [&](int64_t value) { return builder_.constSigned(longT, value); };
    auto ulongConstant = [&](uint64_t value) { return builder_.constInt(ulongT, value); };
    hir::Var *rest = builder_.declareVariable(ulongT, "rest", ulongConstant(0));
    hir::Var *digits = builder_.declareVariable(longT, "digits", longConstant(1));
    builder_.assignTo(builder_.div(ulongT, magnitude, radix), rest);
    // count: while (rest != 0) { digits += 1; rest /= radix; }
    hir::Block *countCondition = builder_.declareBlock("count.cond");
    hir::Block *countBody = builder_.declareBlock("count.body");
    hir::Block *countEnd = builder_.declareBlock("count.end");
    builder_.br(countCondition);
    startBlock(countCondition);
    builder_.condBr(builder_.compare(Op::Ne, ulongT, rest, ulongConstant(0)), countBody, countEnd);
    startBlock(countBody);
    builder_.assignTo(builder_.add(longT, digits, longConstant(1)), digits);
    builder_.assignTo(builder_.div(ulongT, rest, radix), rest);
    builder_.br(countCondition);
    startBlock(countEnd);
    hir::Var *length = builder_.declareVariable(longT, "length", longConstant(0));
    hir::Value *sign = builder_.select(longT, negative, longConstant(1), longConstant(0));
    builder_.assignTo(builder_.add(longT, digits, sign), length);
    hir::Var *out = builder_.declareVariable(stringT, "out", builder_.constString(""));
    builder_.assignTo(builder_.copy(stringT, builder_.stringNew(length)), out);
    hir::Var *position = builder_.declareVariable(longT, "position", longConstant(0));
    builder_.assignTo(builder_.sub(longT, length, longConstant(1)), position);
    builder_.assignTo(builder_.copy(ulongT, magnitude), rest);
    // write: do { digit = rest % radix; out[position] = char; position -= 1; rest /= radix; } while
    // (rest != 0)
    hir::Block *writeBody = builder_.declareBlock("write.body");
    hir::Block *writeEnd = builder_.declareBlock("write.end");
    builder_.br(writeBody);
    startBlock(writeBody);
    hir::Value *digit = builder_.rem(ulongT, rest, radix);
    hir::Value *isNumeral = builder_.compare(Op::Lt, ulongT, digit, ulongConstant(10));
    // mutation 122: handled by the parser side; here only lower case letters are written (L-3.10)
    hir::Value *letter = builder_.add(ulongT, digit, ulongConstant(87)); // 'a' - 10
    hir::Value *numeral = builder_.add(ulongT, digit, ulongConstant(48));
    hir::Value *character = builder_.select(ulongT, isNumeral, numeral, letter);
    builder_.stringSetUnchecked(out, position, builder_.convWrap(ulongT, character, byteT));
    builder_.assignTo(builder_.sub(longT, position, longConstant(1)), position);
    builder_.assignTo(builder_.div(ulongT, rest, radix), rest);
    builder_.condBr(builder_.compare(Op::Ne, ulongT, rest, ulongConstant(0)), writeBody, writeEnd);
    startBlock(writeEnd);
    hir::Block *signBlock = builder_.declareBlock("sign");
    hir::Block *done = builder_.declareBlock("done");
    builder_.condBr(negative, signBlock, done);
    startBlock(signBlock);
    builder_.stringSetUnchecked(out, longConstant(0), builder_.constInt(byteT, '-'));
    builder_.br(done);
    startBlock(done);
    builder_.ret(out);
}

// The valid leading part of `text` in `radix` (DECISIONS.md L-3.5, L-3.10): an optional `-`, an
// optional `0x`/`0b` prefix (`prefix` is the lower case letter, 0 for none), then digits of either
// case until the first character that is not a digit of the radix. No digits is 0. The value wraps
// modulo 2^64, so the caller's narrowing keeps the low bits.
void HirEmitter::emitParseIntegerHelper(hir::Function *function) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *ulongT = hirType(Ty::Ulong);
    hir::Type *byteT = hirType(Ty::Byte);
    hir::Type *boolT = hirType(Ty::Bool);
    hir::Value *text = function->params[0].get();
    hir::Value *radix = function->params[1].get();
    hir::Value *prefix = function->params[2].get();
    auto longConstant = [&](int64_t value) { return builder_.constSigned(longT, value); };
    auto ulongConstant = [&](uint64_t value) { return builder_.constInt(ulongT, value); };
    auto byteConstant = [&](uint64_t value) { return builder_.constInt(byteT, value); };
    auto widen = [&](hir::Value *byte) { return builder_.convWrap(byteT, byte, ulongT); };
    hir::Var *length = builder_.declareVariable(longT, "length", longConstant(0));
    builder_.assignTo(builder_.stringLen(text), length);
    hir::Var *index = builder_.declareVariable(longT, "i", longConstant(0));
    hir::Var *negative = builder_.declareVariable(boolT, "negative", builder_.constBool(false));
    hir::Var *value = builder_.declareVariable(ulongT, "value", ulongConstant(0));
    hir::Var *digit = builder_.declareVariable(ulongT, "digit", ulongConstant(0));
    // sign: `-` when the text is not empty
    hir::Block *signCheck = builder_.declareBlock("sign.check");
    hir::Block *signTake = builder_.declareBlock("sign.take");
    hir::Block *prefixStart = builder_.declareBlock("prefix.start");
    builder_.condBr(builder_.compare(Op::Gt, longT, length, longConstant(0)), signCheck,
                    prefixStart);
    startBlock(signCheck);
    builder_.condBr(builder_.compare(Op::Eq, byteT,
                                     builder_.stringGetUnchecked(text, longConstant(0)),
                                     byteConstant('-')),
                    signTake, prefixStart);
    startBlock(signTake);
    builder_.assignTo(builder_.copy(boolT, builder_.constBool(true)), negative);
    builder_.assignTo(builder_.copy(longT, longConstant(1)), index);
    builder_.br(prefixStart);
    // prefix: `0` then `x`/`b` (either case) when a prefix letter is given and two characters
    // remain
    startBlock(prefixStart);
    hir::Block *prefixZero = builder_.declareBlock("prefix.zero");
    hir::Block *prefixLetter = builder_.declareBlock("prefix.letter");
    hir::Block *prefixTake = builder_.declareBlock("prefix.take");
    hir::Block *digitsStart = builder_.declareBlock("digits.start");
    hir::Value *hasPrefix = builder_.compare(Op::Ne, byteT, prefix, byteConstant(0));
    hir::Value *twoLeft =
        builder_.compare(Op::Lt, longT, builder_.add(longT, index, longConstant(1)), length);
    builder_.condBr(builder_.bitAnd(boolT, hasPrefix, twoLeft), prefixZero, digitsStart);
    startBlock(prefixZero);
    builder_.condBr(builder_.compare(Op::Eq, byteT, builder_.stringGetUnchecked(text, index),
                                     byteConstant('0')),
                    prefixLetter, digitsStart);
    startBlock(prefixLetter);
    hir::Value *second =
        builder_.stringGetUnchecked(text, builder_.add(longT, index, longConstant(1)));
    hir::Value *lowered = builder_.bitOr(byteT, second, byteConstant(0x20));
    builder_.condBr(builder_.compare(Op::Eq, byteT, lowered, prefix), prefixTake, digitsStart);
    startBlock(prefixTake);
    builder_.assignTo(builder_.add(longT, index, longConstant(2)), index);
    builder_.br(digitsStart);
    // digits
    startBlock(digitsStart);
    hir::Block *condition = builder_.declareBlock("digits.cond");
    hir::Block *classify = builder_.declareBlock("digits.classify");
    hir::Block *accept = builder_.declareBlock("digits.accept");
    hir::Block *finish = builder_.declareBlock("digits.end");
    builder_.br(condition);
    startBlock(condition);
    builder_.condBr(builder_.compare(Op::Lt, longT, index, length), classify, finish);
    startBlock(classify);
    hir::Value *character = widen(builder_.stringGetUnchecked(text, index));
    hir::Value *decimal = builder_.subWrap(ulongT, character, ulongConstant('0'));
    // mutation 122: upper case hexadecimal letters are not read (the `| 0x20` is missing)
    hir::Value *folded = compilerMutation() == 122
                             ? character
                             : builder_.bitOr(ulongT, character, ulongConstant(0x20));
    hir::Value *letter = builder_.subWrap(ulongT, folded, ulongConstant('a'));
    hir::Value *isDecimal = builder_.compare(Op::Lt, ulongT, decimal, ulongConstant(10));
    hir::Value *isLetter = builder_.compare(Op::Lt, ulongT, letter, ulongConstant(6));
    hir::Value *lettered = builder_.select(
        ulongT, isLetter, builder_.add(ulongT, letter, ulongConstant(10)), ulongConstant(255));
    builder_.assignTo(builder_.select(ulongT, isDecimal, decimal, lettered), digit);
    builder_.condBr(builder_.compare(Op::Lt, ulongT, digit, radix), accept, finish);
    startBlock(accept);
    builder_.assignTo(builder_.addWrap(ulongT, builder_.mulWrap(ulongT, value, radix), digit),
                      value);
    builder_.assignTo(builder_.add(longT, index, longConstant(1)), index);
    builder_.br(condition);
    startBlock(finish);
    hir::Value *flipped = builder_.subWrap(ulongT, ulongConstant(0), value);
    builder_.ret(builder_.select(ulongT, negative, flipped, value));
}

} // namespace saqut::compiler
