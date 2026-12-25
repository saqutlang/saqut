// The `as` conversion table (#332 step 3; DECISIONS.md L-3, round 8: a plain `as` never panics).
// Every cell lives in castRule; tests: tests/sqt/cast_*.sqt and tests/sqt/error_cast_modes.sqt.
#include "compiler/CastRules.h"

#include "support/CompilerMutation.h"

namespace saqut::compiler {

namespace {

CastRule invalid(Ty source, Ty target) {
    return {CastAction::Invalid, false,
            "cannot convert " + std::string(tyName(source)) + " to " + tyName(target), ""};
}

CastRule badMode(std::string_view mode, std::string message, std::string hint) {
    return {CastAction::Invalid, true, "`as<" + std::string(mode) + ">` " + message,
            std::move(hint)};
}

bool isRoundingMode(std::string_view mode) {
    return mode == "truncate" || mode == "round" || mode == "floor" || mode == "ceil";
}

CastAction roundingAction(std::string_view mode) {
    if (mode == "truncate")
        return CastAction::Truncate;
    if (mode == "round")
        return CastAction::Round;
    if (mode == "floor")
        return compilerMutation() == 30 ? CastAction::Ceil : CastAction::Floor; // mutation 30
    return compilerMutation() == 30 ? CastAction::Floor : CastAction::Ceil;
}

// double -> byte has no direct conversion (DECISIONS.md L-3.4): it goes through int.
CastRule doubleToByte() {
    return {CastAction::Invalid, false, "cannot convert double to byte directly",
            "convert through int: `x as int as byte`"};
}

// Like double -> byte (L-3.4): through int.
CastRule decimalToByte() {
    return {CastAction::Invalid, false, "cannot convert decimal to byte directly",
            "convert through int: `x as int as byte`"};
}

// The string conversions (DECISIONS.md L-3.10-3.13). `mode` is "", "hexadecimal" or "binary".
// Returns Invalid with an empty message when the pair is not a string conversion at all.
CastRule stringRule(Ty source, Ty target, std::string_view mode) {
    bool radixMode = mode == "hexadecimal" || mode == "binary";
    bool parsing = source == Ty::String && isIntegerTy(target);
    bool formatting = isIntegerTy(source) && target == Ty::String;
    if (radixMode && !parsing && !formatting)
        return badMode(mode, "converts only between a string and an integer",
                       "`" + std::string(mode) + "` does not apply to " + tyName(source) + " to " +
                           tyName(target));
    if (parsing)
        return {CastAction::ParseInteger, false, "", ""};
    if (formatting)
        return {CastAction::FormatInteger, false, "", ""};
    if (!mode.empty())
        return {CastAction::Invalid, false, "", ""};
    if (source == Ty::Bool && target == Ty::String)
        return {CastAction::BoolToString, false, "", ""};
    if (source == Ty::String && target == Ty::arrayOf(Ty::Byte))
        return {CastAction::StringToBytes, false, "", ""};
    if (source == Ty::String && target == Ty::arrayOf(Ty::Uint))
        return {CastAction::StringToCodePoints, false, "", ""};
    if (source == Ty::arrayOf(Ty::Byte) && target == Ty::String)
        return {CastAction::BytesToString, false, "", ""};
    if (source == Ty::String && target == Ty::Double)
        return {CastAction::StringToDouble, false, "", ""};
    if (source == Ty::Double && target == Ty::String)
        return {CastAction::DoubleToString, false, "", ""};
    if (source == Ty::String && target == Ty::Decimal)
        return {CastAction::StringToDecimal, false, "", ""};
    if (source == Ty::Decimal && target == Ty::String)
        return {CastAction::DecimalToString, false, "", ""};
    return {CastAction::Invalid, false, "", ""};
}

bool involvesString(Ty source, Ty target) { return source == Ty::String || target == Ty::String; }

// A plain `as`: no mode. It does what the processor does cheapest (DECISIONS.md L-3).
CastRule plainRule(Ty source, Ty target) {
    if (source == target)
        return {CastAction::Identity, false, "", ""};
    if (source.is(TyKind::Enum) && target == Ty::Int) // an enum is an int at run time (7.8)
        return {CastAction::Identity, false, "", ""};
    if (target.is(TyKind::Enum))
        return {CastAction::Invalid, false,
                "cannot convert " + tyName(source) + " to " + tyName(target),
                "use `" + tyName(target) + ".from(n)`, which checks the value"};
    // Widening keeps the value; every other integer conversion keeps the low bits.
    if (isIntegerTy(source) && isIntegerTy(target)) {
        bool widening = integerMinimum(target) <= integerMinimum(source) &&
                        integerMaximum(target) >= integerMaximum(source);
        if (widening)
            return {CastAction::Checked, false, "", ""}; // `conv` of a value that always fits
        // mutation 31: a plain narrowing is checked again (panics when the value does not fit)
        return {compilerMutation() == 31 ? CastAction::Checked : CastAction::Wrap, false, "", ""};
    }
    if (isIntegerTy(source) && target == Ty::Double) // may round for long/ulong: IEEE, no panic
        return {CastAction::Checked, false, "", ""};
    if (source == Ty::Double && target == Ty::Byte)
        return doubleToByte();
    if (source == Ty::Double && isIntegerTy(target)) {
        if (compilerMutation() == 34) // mutation 34: a plain double -> integer `as` rounds
            return {CastAction::Round, false, "", ""};
        return {CastAction::Truncate, false, "", ""};
    }
    // K-138: to decimal (integers exact, a double by its shortest text), from decimal like a
    // double: the fraction is cut, out of range saturates.
    if (target == Ty::Decimal && (isIntegerTy(source) || source == Ty::Double))
        return {CastAction::Checked, false, "", ""};
    if (source == Ty::Decimal && target == Ty::Double)
        return {CastAction::Checked, false, "", ""};
    if (source == Ty::Decimal && target == Ty::Byte)
        return decimalToByte();
    if (source == Ty::Decimal && isIntegerTy(target))
        return {CastAction::Truncate, false, "", ""};
    return invalid(source, target);
}

} // namespace

CastRule castRule(Ty source, Ty target, std::string_view mode) {
    if (mode.empty() && involvesString(source, target)) {
        CastRule rule = stringRule(source, target, mode);
        return rule.action == CastAction::Invalid ? invalid(source, target) : rule;
    }
    if (mode == "hexadecimal" || mode == "binary") {
        CastRule rule = stringRule(source, target, mode);
        return rule.action == CastAction::Invalid && !rule.badMode ? invalid(source, target) : rule;
    }
    if (mode.empty())
        return plainRule(source, target);
    if (involvesString(source, target)) // a numeric mode on a string conversion (L-3.12)
        return badMode(mode, "is for number to number conversions",
                       "a string converts with a plain `as`, `as<hexadecimal>` or `as<binary>`");
    bool numeric = isNumericTy(source) && isNumericTy(target);
    if (!numeric)
        return invalid(source, target);
    if (source == target)
        return badMode(
            mode, "has nothing to do: the value already has type " + std::string(tyName(target)),
            "remove the conversion");
    if (target == Ty::Double)
        return badMode(mode, "cannot be used for a conversion to double",
                       "integer to double needs no mode: use a plain `as`");
    if (target == Ty::Decimal)
        return badMode(mode, "cannot be used for a conversion to decimal",
                       "a conversion to decimal needs no mode: use a plain `as`");
    if (mode == "wrap" || mode == "clamp") {
        if (source == Ty::Double || source == Ty::Decimal)
            return badMode(mode, "cannot convert " + std::string(tyName(source)),
                           "choose a rounding mode: truncate, round, floor or ceil");
        if (mode == "clamp" && compilerMutation() != 32) // mutation 32: clamp behaves like wrap
            return {CastAction::Clamp, false, "", ""};
        return {CastAction::Wrap, false, "", ""};
    }
    if (isRoundingMode(mode)) {
        if (source == Ty::Double && target == Ty::Byte)
            return doubleToByte();
        if (source == Ty::Decimal && target == Ty::Byte)
            return decimalToByte();
        if (source != Ty::Double && source != Ty::Decimal)
            return badMode(mode, "needs a double source, found " + std::string(tyName(source)),
                           "integer conversions use a plain `as`, `as<wrap>` or `as<clamp>`");
        return {roundingAction(mode), false, "", ""};
    }
    return badMode(mode, "is not a known mode",
                   "modes: wrap clamp truncate round floor ceil hexadecimal binary");
}

__int128 integerMinimum(Ty type) {
    if (!isSignedIntegerTy(type))
        return 0;
    return -(static_cast<__int128>(1) << (bitsOf(type) - 1));
}

__int128 integerMaximum(Ty type) {
    unsigned bits = isSignedIntegerTy(type) ? bitsOf(type) - 1 : bitsOf(type);
    return (static_cast<__int128>(1) << bits) - 1;
}

} // namespace saqut::compiler
