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

Ty integerLiteralType(Ty hint) { return isIntegerTy(hint) ? hint : Ty::Int; }

bool rejectsIntegerLiteral(Ty hint) {
    return !isIntegerTy(hint) && hint != Ty::Error && hint != Ty::Void && isNumericTy(hint);
}

bool literalFits(Ty type, uint64_t magnitude, bool negated) {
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

bool canNegate(Ty type) { return isSignedIntegerTy(type) || type == Ty::Double; }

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

} // namespace saqut::compiler
