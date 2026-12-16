// The `as` conversion table (#332 step 3, saQut decisions 1-3 in the issue). Every cell lives in
// castRule; tests: tests/sqt/cast_*.sqt and tests/sqt/error_cast_modes.sqt.
#include "compiler/CastRules.h"

#include "compiler/CompilerMutation.h"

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

// A plain `as`: no mode.
CastRule plainRule(Ty source, Ty target) {
    if (source == target)
        return {CastAction::Identity, false, "", ""};
    if (isIntegerTy(source) && isIntegerTy(target)) // mutation 31: narrowing wraps silently
        return {compilerMutation() == 31 ? CastAction::Wrap : CastAction::Checked, false, "", ""};
    if (isIntegerTy(source) && target == Ty::Double) // may round for long/ulong: IEEE, no panic
        return {CastAction::Checked, false, "", ""};
    if (source == Ty::Double && isIntegerTy(target)) {
        if (compilerMutation() == 34) // mutation 34: a plain double -> integer `as` is accepted
            return {CastAction::Truncate, false, "", ""};
        return {CastAction::Invalid, true,
                "converting double to " + std::string(tyName(target)) + " needs a mode",
                "choose a mode: truncate, round, floor or ceil, for example `x as<round> " +
                    std::string(tyName(target)) + "`"};
    }
    return invalid(source, target);
}

} // namespace

CastRule castRule(Ty source, Ty target, std::string_view mode) {
    if (mode.empty())
        return plainRule(source, target);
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
    if (mode == "wrap" || mode == "clamp") {
        if (source == Ty::Double)
            return badMode(mode, "cannot convert double",
                           "choose a rounding mode: truncate, round, floor or ceil");
        if (mode == "clamp" && compilerMutation() != 32) // mutation 32: clamp behaves like wrap
            return {CastAction::Clamp, false, "", ""};
        return {CastAction::Wrap, false, "", ""};
    }
    if (isRoundingMode(mode)) {
        if (source != Ty::Double)
            return badMode(mode, "needs a double source, found " + std::string(tyName(source)),
                           "integer conversions use a plain `as`, `as<wrap>` or `as<clamp>`");
        return {roundingAction(mode), false, "", ""};
    }
    return badMode(mode, "is not a known mode", "modes: wrap clamp truncate round floor ceil");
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
