// StringEmitter: see StringEmitter.h.
#include "compiler/emit/StringEmitter.h"
#include "compiler/CastRules.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExternEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The largest value of an integer type as 64 bits; `signedMaximum` for the positive side of a
// signed type, otherwise the full unsigned range of its width.
uint64_t maximumOf(Ty type, bool signedMaximum) {
    unsigned bits = bitsOf(type);
    if (signedMaximum)
        bits -= 1;
    return bits >= 64 ? ~uint64_t{0} : (uint64_t{1} << bits) - 1;
}

uint64_t radixOf(std::string_view mode) {
    if (mode == "hexadecimal")
        return 16;
    return mode == "binary" ? 2 : 10;
}

// The unsigned integer type of the same width: the bit pattern of a value (hexadecimal, binary).
Ty unsignedOfSameWidth(Ty type) {
    switch (bitsOf(type)) {
    case 8:
        return Ty::Byte;
    case 32:
        return Ty::Uint;
    default:
        return Ty::Ulong;
    }
}

} // namespace

Val StringEmitter::emitStringConversion(const frontend::SyntaxNode &node, CastAction action,
                                        const Val &value, Ty from, Ty to) {
    std::string_view mode = node.text;
    Val result{nullptr, Own::Owned, to};
    switch (action) {
    case CastAction::StringToBytes:
        result.value = emitStringToBytes(value.value);
        break;
    case CastAction::StringToCodePoints:
        result.value =
            builder_.call(functions_.standardFunction("stringToCodePoints"), {value.value});
        break;
    case CastAction::BytesToString:
        result.value = emitBytesToString(value.value);
        break;
    case CastAction::BoolToString:
        result.value = builder_.call(functions_.standardFunction("boolText"), {value.value});
        break;
    case CastAction::FormatInteger:
        result = emitFormatInteger(value, from, mode);
        break;
    case CastAction::ParseInteger:
        result = emitParseInteger(node, value, to, mode);
        counting_.releaseIfOwned(value);
        return result;
    case CastAction::DoubleToString:
        result.value =
            builder_.call(externs_.runtimeExtern(hir::RuntimeId::rt_f64_to_string), {value.value});
        break;
    case CastAction::DecimalToString:
        result.value =
            builder_.callRuntime(builder_.stringType(), "rt_dec_to_string", {value.value});
        break;
    default: // StringToDouble, StringToDecimal
        std::vector<hir::Value *> arguments = {value.value};
        for (hir::Value *site : callSites_.siteArguments(node)) // a panic points at the `as`
            arguments.push_back(site);
        result = {
            builder_.call(externs_.runtimeExtern(action == CastAction::StringToDecimal
                                                     ? hir::RuntimeId::rt_string_to_dec_checked
                                                     : hir::RuntimeId::rt_string_to_f64),
                          arguments),
            Own::Plain, to};
        break;
    }
    counting_.releaseIfOwned(value);
    return result;
}

// An integer as text: std `formatInteger` takes (magnitude, negative, radix). Decimal writes a
// minus sign for a negative signed value; hexadecimal and binary write the bit pattern of the
// value at the width of its type (`-1 as int` is `ffffffff`, L-3.10), always in lower case.
Val StringEmitter::emitFormatInteger(const Val &value, Ty from, std::string_view mode) {
    hir::Type *longT = types_.hirType(Ty::Long);
    hir::Type *ulongT = types_.hirType(Ty::Ulong);
    hir::Type *sourceT = types_.hirType(from);
    hir::Value *magnitude = nullptr;
    hir::Value *negative = builder_.constBool(false);
    if (mode.empty() && isSignedIntegerTy(from)) {
        hir::Value *wide =
            from == Ty::Long ? value.value : builder_.convWrap(sourceT, value.value, longT);
        negative = builder_.compare(hir::Op::Lt, longT, wide, builder_.constSigned(longT, 0));
        hir::Value *flipped = builder_.subWrap(longT, builder_.constSigned(longT, 0), wide);
        magnitude =
            builder_.convWrap(longT, builder_.select(longT, negative, flipped, wide), ulongT);
    } else if (mode.empty()) {
        magnitude =
            from == Ty::Ulong ? value.value : builder_.convWrap(sourceT, value.value, ulongT);
    } else {
        Ty pattern = unsignedOfSameWidth(from);
        hir::Value *bits = pattern == from
                               ? value.value
                               : builder_.convWrap(sourceT, value.value, types_.hirType(pattern));
        magnitude =
            pattern == Ty::Ulong ? bits : builder_.convWrap(types_.hirType(pattern), bits, ulongT);
    }
    hir::Value *radix = builder_.constInt(ulongT, radixOf(mode));
    return {
        builder_.call(functions_.standardFunction("formatInteger"), {magnitude, negative, radix}),
        Own::Owned, Ty::String};
}

// `__element_text(x)` of the concrete type of `x`: a string is quoted, an array shows itself
// (std `arrayToString`), every other type uses its std `toString` member.
Val StringEmitter::emitElementText(const SyntaxNode &node, const Val &value) {
    Ty type = value.type;
    std::vector<hir::Value *> values = {value.value};
    hir::Function *callee = nullptr;
    FunctionInfo *found = nullptr;
    if (type == Ty::String && compilerMutation() == 144) // mutation 144: strings are not quoted
        return {value.value, Own::Borrowed, Ty::String};
    if (type == Ty::String) {
        callee = functions_.standardFunction("quoteText");
    } else if (type.is(TyKind::Array)) {
        found = program_.standardFunctions.at("arrayToString");
        callee = functions_.functionInstance(*found, {type.element()});
        values.push_back(builder_.constSigned(types_.hirType(Ty::Int), 100));
    } else {
        for (auto &info : program_.functions)
            if (info->module->isStandard && info->name == "toString" &&
                info->typeParameters.empty() && info->parameters.size() == 1 &&
                info->parameters[0] == type)
                found = info.get();
        if (found == nullptr) {
            callee = nullptr;
        } else {
            functions_.declareOne(*found);
            callee = functions_.functionOf(found);
        }
    }
    if (callee == nullptr) { // no text function for this type (a struct): its type name
        return {builder_.stringConst(tyName(type)), Own::Borrowed, Ty::String};
    }
    if (found != nullptr && callSites_.needsSite(*found))
        for (hir::Value *site : callSites_.siteArguments(node))
            values.push_back(site);
    return {builder_.call(callee, values), Own::Owned, Ty::String};
}

// Text as an integer (K-79): std `parseInteger` reads the text strictly against the limits of the
// target and panics when it is not a number or does not fit; it returns the 64 bits of the value
// (a negative one wrapped), which the target then narrows without loss. Decimal accepts a `-`
// down to the type's minimum; hexadecimal and binary read a bit pattern up to the type's width.
Val StringEmitter::emitParseInteger(const frontend::SyntaxNode &node, const Val &value, Ty to,
                                    std::string_view mode) {
    hir::Type *ulongT = types_.hirType(Ty::Ulong);
    uint64_t prefix = mode == "hexadecimal" ? 'x' : (mode == "binary" ? 'b' : 0);
    bool decimal = mode.empty();
    bool signedTarget = isSignedIntegerTy(to);
    uint64_t positiveLimit = maximumOf(to, decimal && signedTarget);
    if (compilerMutation() == 122) // mutation 122: a pattern is limited like a signed value
        positiveLimit = maximumOf(to, signedTarget);
    uint64_t negativeLimit = decimal && signedTarget ? positiveLimit + 1 : 0;
    std::vector<hir::Value *> arguments = {value.value, builder_.constInt(ulongT, radixOf(mode)),
                                           builder_.constInt(types_.hirType(Ty::Byte), prefix),
                                           builder_.constInt(ulongT, positiveLimit),
                                           builder_.constInt(ulongT, negativeLimit)};
    for (hir::Value *site :
         callSites_.siteArguments(node)) // a panic points at the `as`, not at std/string.sqt
        arguments.push_back(site);
    hir::Value *parsed = builder_.call(functions_.standardFunction("parseInteger"), arguments);
    hir::Value *narrowed =
        to == Ty::Ulong ? parsed : builder_.convWrap(ulongT, parsed, types_.hirType(to));
    return {narrowed, Own::Plain, to};
}

// The bytes [from, from + count) of `text` as a new string: the allocation and the full copy, in
// this order and block, as the verifier rule of string_new_uninit asks.
hir::Value *StringEmitter::emitStringSlice(hir::Value *text, hir::Value *from, hir::Value *count) {
    if (compilerMutation() == 133) // mutation 133: the slice is one byte short
        count = builder_.sub(types_.hirType(Ty::Long), count,
                             builder_.constSigned(types_.hirType(Ty::Long), 1));
    // the runtime hands out a ready string for one ASCII byte and allocates for anything else
    return builder_.callRuntime(types_.hirType(Ty::String), "rt_string_slice", {text, from, count});
}

// `s as byte[]`: a new array of the UTF-8 bytes (a copy: L-3.10).
hir::Value *StringEmitter::emitStringToBytes(hir::Value *text) {
    hir::Value *count = builder_.stringLen(text);
    if (compilerMutation() == 121) // mutation 121: the array is one byte short
        count = builder_.sub(types_.hirType(Ty::Long), count,
                             builder_.constSigned(types_.hirType(Ty::Long), 1));
    hir::Value *bytes = builder_.arrayNewUninit(types_.hirType(Ty::Byte), count);
    builder_.bytesCopy(bytes, builder_.constSigned(types_.hirType(Ty::Long), 0), text,
                       builder_.constSigned(types_.hirType(Ty::Long), 0), count);
    return bytes;
}

// `bytes as string`: the bytes as they are, no UTF-8 validation (L-3.11).
hir::Value *StringEmitter::emitBytesToString(hir::Value *bytes) {
    hir::Value *count = builder_.arrayLen(types_.hirType(Ty::Byte), bytes);
    hir::Value *text = builder_.stringNewUninit(count);
    builder_.bytesCopy(text, builder_.constSigned(types_.hirType(Ty::Long), 0), bytes,
                       builder_.constSigned(types_.hirType(Ty::Long), 0), count);
    return text;
}

} // namespace saqut::compiler::emit
