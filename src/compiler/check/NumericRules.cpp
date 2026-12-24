// See NumericRules.h.
#include "compiler/check/NumericRules.h"

#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

bool isLiteralLike(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Integer:
    case NodeKind::Double:
        return true;
    case NodeKind::Paren:
        return isLiteralLike(*node.children[0]);
    case NodeKind::Unary:
        return node.text == "-" && isLiteralLike(*node.children[0]);
    default:
        return false;
    }
}

decimal::Parse decimalLiteral(const SyntaxNode &literal, bool negated, __int128 &raw) {
    bool wide = literal.wide && compilerMutation() != 386; // mutation 386: placeholder value
    if (literal.kind == NodeKind::Integer && !wide) {      // below 2^64: every one fits
        __int128 value =
            static_cast<__int128>(literal.integerValue) * static_cast<__int128>(decimal::kOne);
        raw = negated && compilerMutation() != 326 ? -value : value; // mutation 326: sign lost
        return decimal::Parse::Ok;
    }
    std::string text = negated && compilerMutation() != 326 ? "-" : "";
    text += literal.text;
    if (compilerMutation() == 325) { // mutation 325: the literal goes through double
        double value = negated ? -literal.doubleValue : literal.doubleValue;
        return decimal::fromDouble(value, raw, true) ? decimal::Parse::Ok : decimal::Parse::Range;
    }
    if (literal.kind == NodeKind::Double && text.find_first_of("eE") != std::string::npos) {
        if (compilerMutation() == 780) // mutation 780: the exponent is ignored
            return decimal::parse(text.substr(0, text.find_first_of("eE")), raw, true);
        // mutation 781: digits past the 18th of an exponent literal are cut
        return decimal::parseExponent(text, raw, compilerMutation() == 781);
    }
    return decimal::parse(text, raw, true);
}

Ty integerLiteralType(Ty hint) { return isIntegerTy(hint) || hint == Ty::Decimal ? hint : Ty::Int; }

bool rejectsIntegerLiteral(Ty hint) { return hint == Ty::Double; }

bool literalFits(Ty type, uint64_t magnitude, bool negated) {
    if (type == Ty::Decimal) // reaches 1.7e20: every u64
        return true;
    unsigned bits = bitsOf(type);
    uint64_t limit = 0;
    if (isSignedIntegerTy(type))
        limit = negated ? uint64_t(1) << (bits - 1) : (uint64_t(1) << (bits - 1)) - 1;
    else
        limit = bits == 64 ? UINT64_MAX : (uint64_t(1) << bits) - 1;
    if (negated && !isSignedIntegerTy(type))
        return false;
    return magnitude <= limit || compilerMutation() == 20; // mutation 20: no range check
}

bool canNegate(Ty type) {
    return isSignedIntegerTy(type) || type == Ty::Double || type == Ty::Decimal;
}

bool canComplement(Ty type) { return isIntegerTy(type); }

Ty binaryOperatorResult(const std::string &op, Ty type) {
    bool allowed = false;
    Ty result = type;
    if (op == "+") {
        allowed = isNumericTy(type) || type == Ty::String;
    } else if (op == "-" || op == "*" || op == "/" || op == "%") {
        allowed = isNumericTy(type);
    } else if (op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>") {
        allowed = isIntegerTy(type);
    } else if (op == "<" || op == "<=" || op == ">" || op == ">=") {
        allowed = isComparable(type);
        result = Ty::Bool;
    } else if (op == "==" || op == "!=") {
        allowed = isEquatable(type);
        result = Ty::Bool;
    } else if (op == "&&" || op == "||") {
        allowed = type == Ty::Bool;
    }
    return allowed ? result : Ty::Error;
}

bool isComparable(Ty type) {
    return isNumericTy(type) || type == Ty::String; // K-91: string compares by bytes
}

bool isEquatable(Ty type) {
    return isNumericTy(type) || type == Ty::Bool || type == Ty::String || type.is(TyKind::Enum);
}

bool isHashable(Ty type) {
    return isIntegerTy(type) || type == Ty::Bool || type == Ty::String || type.is(TyKind::Enum);
}

} // namespace saqut::compiler
