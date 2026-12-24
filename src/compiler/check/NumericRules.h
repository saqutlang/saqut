// The rules of the built-in value types in one place: how a number literal gets its type and what
// each operator and generic constraint accepts. A new numeric type is added here (conversions with
// `as` are in compiler/CastRules.cpp; which types are numbers or integers in compiler/Types.h).
#pragma once

#include "compiler/Types.h"

#include "frontend/SyntaxTree.h"
#include "support/DecimalText.h"

#include <cstdint>
#include <string>

namespace saqut::compiler {

// A number literal, possibly negated or in parentheses: it takes its type from the context.
bool isLiteralLike(const frontend::SyntaxNode &node);

// A number literal where `decimal` is expected is read from its text, exactly (K-138). A literal
// with an exponent is Syntax; `raw` is the value times 10^18 and is written only on Ok.
decimal::Parse decimalLiteral(const frontend::SyntaxNode &literal, bool negated, __int128 &raw);

// The type of an integer literal where `hint` is expected.
Ty integerLiteralType(Ty hint);
// An integer literal cannot be written where `hint` (a number that is not an integer) is expected.
bool rejectsIntegerLiteral(Ty hint);
// Whether the integer `type` holds the literal; `negated` allows -2^(n-1) for signed types.
bool literalFits(Ty type, uint64_t magnitude, bool negated);

bool canNegate(Ty type);     // unary `-`
bool canComplement(Ty type); // unary `~`
// The result of `left op right` for two operands of the type `type`; Ty::Error: not allowed.
Ty binaryOperatorResult(const std::string &op, Ty type);

// The built-in generic constraints (DECISIONS.md L-7.10) for a type that is no type parameter.
bool isComparable(Ty type); // `<`, `<=`, `>`, `>=`
bool isEquatable(Ty type);  // `==`, `!=`
bool isHashable(Ty type);   // `__hash`, the keys of `Map` (K-158)

} // namespace saqut::compiler
