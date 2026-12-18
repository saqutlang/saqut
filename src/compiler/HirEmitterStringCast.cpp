// HIR generation: the string conversions of `as` (DECISIONS.md L-3.10-3.13). Every conversion is
// one call of a generated `sqt.builtin.*` HIR function (HirEmitterConversionHelpers.cpp), never a
// user-visible call and never a C++ runtime call; the two double conversions are the one exception
// (L-3.13). The operand is only borrowed by the helper, so an owned operand is released after it.
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

namespace {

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
        result.value =
            builder_.call(conversionHelper(ConversionHelper::StringToBytes), {value.value});
        break;
    case CastAction::StringToCodePoints:
        result.value =
            builder_.call(conversionHelper(ConversionHelper::StringToCodePoints), {value.value});
        break;
    case CastAction::BytesToString:
        result.value =
            builder_.call(conversionHelper(ConversionHelper::BytesToString), {value.value});
        break;
    case CastAction::FormatInteger:
        result = emitFormatInteger(value, from, mode);
        break;
    case CastAction::ParseInteger:
        result = emitParseInteger(value, to, mode);
        releaseIfOwned(value);
        return result;
    case CastAction::DoubleToString:
        result.value = builder_.call(
            externFunction("rt_f64_to_string", hirType(Ty::String), {hirType(Ty::Double)}),
            {value.value});
        break;
    default: // StringToDouble
        result = {builder_.call(externFunction("rt_string_to_f64", hirType(Ty::Double),
                                               {hirType(Ty::String)}),
                                {value.value}),
                  Own::Plain, to};
        break;
    }
    releaseIfOwned(value);
    return result;
}

// An integer as text: the helper takes (magnitude, negative, radix). Decimal writes a minus sign
// for a negative signed value; hexadecimal and binary write the bit pattern of the value at the
// width of its type (`-1 as int` is `ffffffff`, L-3.10), always in lower case.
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
    return {builder_.call(conversionHelper(ConversionHelper::FormatInteger),
                          {magnitude, negative, radix}),
            Own::Owned, Ty::String};
}

// Text as an integer: the helper returns the low 64 bits of the value it read (a wrapped negation
// for a leading `-`); the target keeps its low bits like a plain `as` (L-3.2, L-3.5).
HirEmitter::Val HirEmitter::emitParseInteger(const Val &value, Ty to, std::string_view mode) {
    hir::Type *ulongT = hirType(Ty::Ulong);
    uint64_t prefix = mode == "hexadecimal" ? 'x' : (mode == "binary" ? 'b' : 0);
    hir::Value *parsed = builder_.call(conversionHelper(ConversionHelper::ParseInteger),
                                       {value.value, builder_.constInt(ulongT, radixOf(mode)),
                                        builder_.constInt(hirType(Ty::Byte), prefix)});
    hir::Value *narrowed =
        to == Ty::Ulong ? parsed : builder_.convWrap(ulongT, parsed, hirType(to));
    return {narrowed, Own::Plain, to};
}

} // namespace saqut::compiler
