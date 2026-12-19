// HIR generation: the string conversions of `as` (DECISIONS.md L-3.10-3.13, K-73, K-79). The
// bodies are saQut code in std/string.sqt; this file only picks their arguments and binds the
// call (always inlined, HirEmitter::standardFunction). The byte copies are memory instructions
// (HirEmitterIntrinsic.cpp); the two double conversions are the one C++ runtime call (L-3.13).
// The operand is only borrowed, so an owned operand is released after the call.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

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

HirEmitter::Val HirEmitter::emitStringConversion(const frontend::SyntaxNode &node,
                                                 CastAction action, const Val &value, Ty from,
                                                 Ty to) {
    std::string_view mode = node.text;
    Val result{nullptr, Own::Owned, to};
    switch (action) {
    case CastAction::StringToBytes:
        result.value = emitStringToBytes(value.value);
        break;
    case CastAction::StringToCodePoints:
        result.value = builder_.call(standardFunction("stringToCodePoints"), {value.value});
        break;
    case CastAction::BytesToString:
        result.value = emitBytesToString(value.value);
        break;
    case CastAction::FormatInteger:
        result = emitFormatInteger(value, from, mode);
        break;
    case CastAction::ParseInteger:
        result = emitParseInteger(node, value, to, mode);
        releaseIfOwned(value);
        return result;
    case CastAction::DoubleToString:
        result.value = builder_.call(
            externFunction("rt_f64_to_string", hirType(Ty::String), {hirType(Ty::Double)}),
            {value.value});
        break;
    default: // StringToDouble
        std::vector<hir::Value *> arguments = {value.value};
        for (hir::Value *site : siteArguments(node)) // a panic points at the `as`
            arguments.push_back(site);
        result = {builder_.call(externFunction("rt_string_to_f64", hirType(Ty::Double),
                                               {hirType(Ty::String), hirType(Ty::String),
                                                hirType(Ty::Int), hirType(Ty::Int)}),
                                arguments),
                  Own::Plain, to};
        break;
    }
    releaseIfOwned(value);
    return result;
}

// An integer as text: std `formatInteger` takes (magnitude, negative, radix). Decimal writes a
// minus sign for a negative signed value; hexadecimal and binary write the bit pattern of the
// value at the width of its type (`-1 as int` is `ffffffff`, L-3.10), always in lower case.
HirEmitter::Val HirEmitter::emitFormatInteger(const Val &value, Ty from, std::string_view mode) {
    hir::Type *longT = hirType(Ty::Long);
    hir::Type *ulongT = hirType(Ty::Ulong);
    hir::Type *sourceT = hirType(from);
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
                               : builder_.convWrap(sourceT, value.value, hirType(pattern));
        magnitude = pattern == Ty::Ulong ? bits : builder_.convWrap(hirType(pattern), bits, ulongT);
    }
    hir::Value *radix = builder_.constInt(ulongT, radixOf(mode));
    return {builder_.call(standardFunction("formatInteger"), {magnitude, negative, radix}),
            Own::Owned, Ty::String};
}

// Text as an integer (K-79): std `parseInteger` reads the text strictly against the limits of the
// target and panics when it is not a number or does not fit; it returns the 64 bits of the value
// (a negative one wrapped), which the target then narrows without loss. Decimal accepts a `-`
// down to the type's minimum; hexadecimal and binary read a bit pattern up to the type's width.
HirEmitter::Val HirEmitter::emitParseInteger(const frontend::SyntaxNode &node, const Val &value, Ty to,
                                             std::string_view mode) {
    hir::Type *ulongT = hirType(Ty::Ulong);
    uint64_t prefix = mode == "hexadecimal" ? 'x' : (mode == "binary" ? 'b' : 0);
    bool decimal = mode.empty();
    bool signedTarget = isSignedIntegerTy(to);
    uint64_t positiveLimit = maximumOf(to, decimal && signedTarget);
    if (compilerMutation() == 122) // mutation 122: a pattern is limited like a signed value
        positiveLimit = maximumOf(to, signedTarget);
    uint64_t negativeLimit = decimal && signedTarget ? positiveLimit + 1 : 0;
    std::vector<hir::Value *> arguments = {
        value.value, builder_.constInt(ulongT, radixOf(mode)),
        builder_.constInt(hirType(Ty::Byte), prefix), builder_.constInt(ulongT, positiveLimit),
        builder_.constInt(ulongT, negativeLimit)};
    for (hir::Value *site : siteArguments(node)) // a panic points at the `as`, not at std/string.sqt
        arguments.push_back(site);
    hir::Value *parsed = builder_.call(standardFunction("parseInteger"), arguments);
    hir::Value *narrowed =
        to == Ty::Ulong ? parsed : builder_.convWrap(ulongT, parsed, hirType(to));
    return {narrowed, Own::Plain, to};
}

} // namespace saqut::compiler
