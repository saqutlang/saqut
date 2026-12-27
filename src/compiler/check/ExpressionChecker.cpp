// See ExpressionChecker.h.
#include "compiler/CastRules.h"
#include "compiler/check/BodyChecker.h"
#include "compiler/check/CallChecker.h"
#include "compiler/check/NumericRules.h"
#include "support/CompilerMutation.h"
#include <cstdint>
#include <utility>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

ExpressionChecker::ExpressionChecker(BodyChecker &check)
    : CheckerPart(check.context()), check_(check), types_(check.types), uses_(check.uses),
      standard_(check.standard) {}

Ty ExpressionChecker::checkExpression(const SyntaxNode &node, Ty outerHint) {
    // A literal or an arithmetic result written where an opt<T> is expected is a T (`null` and the
    // value-producing forms keep the opt hint).
    Ty hint = outerHint.is(TyKind::Result) ? outerHint.element() : outerHint;
    hint = hint.is(TyKind::Optional) ? hint.element() : hint;
    // a lambda or a function-typed name is a value only as a direct call argument (DECISIONS.md
    // L-5.3)
    bool functionAllowed = std::exchange(body_.functionValueAllowed, false);
    switch (node.kind) {
    case NodeKind::Integer:
        return record(node, checkIntegerLiteral(node, hint, false));
    case NodeKind::Double:
        if (isIntegerTy(hint)) {
            report(DiagnosticCode::TypeMismatch, node,
                   "a fractional literal cannot be used as " + std::string(tyName(hint)));
            return record(node, Ty::Error);
        }
        if (hint == Ty::Decimal)
            return record(node, checkDecimalLiteral(node, false));
        return record(node, Ty::Double);
    case NodeKind::String:
        return record(node, Ty::String);
    case NodeKind::Bool:
        return record(node, Ty::Bool);
    case NodeKind::Paren:
        return record(node, checkExpression(*node.children[0], hint));
    case NodeKind::ShareArgument: // send and spawn arguments are checked by checkArgumentValue
        return checkShareKeyword(node, hint);
    case NodeKind::OutArgument:
        report(DiagnosticCode::InvalidOperandType, node,
               "`out` is only written before an argument of an `out` parameter",
               "`out` parameters belong to the functions of an `extern` block");
        checkExpression(*node.children[0], Ty::Error);
        return Ty::Error;
    case NodeKind::CopyArgument:
        return checkCopyKeyword(node, hint);
    case NodeKind::Name:
        return checkName(node, functionAllowed);
    case NodeKind::Unary:
        return record(node, checkUnary(node, hint));
    case NodeKind::Binary:
        if (node.text == "??")
            return record(node, check_.flow.checkCoalesce(node, outerHint));
        if ((node.text == "==" || node.text == "!=") &&
            (node.children[0]->kind == NodeKind::Null || node.children[1]->kind == NodeKind::Null))
            return record(node, check_.flow.checkNullComparison(node));
        return record(node, checkBinary(node, hint));
    case NodeKind::IfExpression:
        return record(node, check_.flow.checkIfExpression(node, outerHint));
    case NodeKind::SwitchExpression:
        return record(node, check_.flow.checkSwitchExpression(node, outerHint));
    case NodeKind::Else:
        return record(node, check_.flow.checkElseBlock(node, outerHint));
    case NodeKind::Catch:
        return record(node, check_.flow.checkCatch(node, outerHint));
    case NodeKind::Propagate:
        return record(node, check_.flow.checkPropagate(node));
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return record(node, check_.flow.checkLoopExpression(node, outerHint));
    case NodeKind::Cast:
        return record(node, checkCast(node));
    case NodeKind::Call:
        return checkCallExpression(node);
    case NodeKind::ArrayLiteral:
        return record(node, checkArrayLiteral(node, hint));
    case NodeKind::StructLiteral:
        return record(node, checkStructLiteral(node, hint));
    case NodeKind::Index:
        return record(node, checkIndex(node));
    case NodeKind::Member:
        return record(node, check_.members.checkMember(node));
    case NodeKind::This:
        return record(node, check_.members.checkThis(node, false));
    case NodeKind::New:
        return record(node, check_.members.checkNew(node));
    case NodeKind::Lambda:
        return checkLambdaExpression(node, functionAllowed);
    case NodeKind::ErrorExpression:
        return record(node, Ty::Error); // the parser already reported it
    case NodeKind::SpreadArgument:      // a call of a variadic function handles its own `...array`
        report(DiagnosticCode::InvalidVariadic, node,
               "`...` spreads an array only into a variadic parameter");
        checkValue(*node.children[0], Ty::Error);
        return record(node, Ty::Error);
    case NodeKind::Null: // `return null;` in a Result<opt<T>> function is a success holding null
        return record(node,
                      check_.flow.checkNull(node, outerHint.is(TyKind::Result) ? outerHint.element()
                                                                               : outerHint));
    default:
        report(DiagnosticCode::NotSupportedYet, node, "this expression form is not supported yet");
        return record(node, Ty::Error);
    }
}

// `share` written where no argument of `send` or `spawn` is.
Ty ExpressionChecker::checkShareKeyword(const SyntaxNode &node, Ty hint) {
    if (body_.sharingGlobal)
        return check_.threads.checkShare(node, hint);
    report(DiagnosticCode::MoveOutsideThreadBoundary, node,
           "`share` is only valid in `send`, `spawn` and a module `const`");
    checkExpression(*node.children[0], Ty::Error);
    return Ty::Error;
}

// K-121/13: what leaves or enters a `lock` block is a copy.
Ty ExpressionChecker::checkCopyKeyword(const SyntaxNode &node, Ty hint) {
    if (body_.lockDepth > 0) {
        Ty type = checkExpression(*node.children[0], hint);
        if (type != Ty::Error)
            types_.requireSendable(node, type, "copy");
        return record(node, type.unshared());
    }
    report(DiagnosticCode::MoveOutsideThreadBoundary, node,
           "`copy` is only valid in `send`, `spawn`, `lock` and `let x : T = copy ...`");
    checkExpression(*node.children[0], hint);
    return Ty::Error;
}

// A name used as a value: a local, a module value, or an error that says what it is.
Ty ExpressionChecker::checkName(const SyntaxNode &node, bool functionAllowed) {
    const Symbol *symbol = check_.scopes.resolveName(node, std::string(node.text), false);
    const ModuleValueInfo *constant =
        symbol == nullptr ? check_.scopes.findModuleValue(std::string(node.text)) : nullptr;
    if (symbol != nullptr && compilerMutation() == 104) { // mutation 104: a shadowed global counts
        if (const ModuleValueInfo *shadowed = check_.scopes.findModuleValue(std::string(node.text)))
            uses_.noteRead(*shadowed, node, false);
    }
    if (constant != nullptr) { // a module-level value: a literal const is inlined, else a global
        program_.valueReads[&node] = constant;
        uses_.noteRead(*constant, node, false);
        return record(node, constant->type);
    }
    if (symbol == nullptr && typeKeyword(std::string(node.text)) != Ty::Error) {
        report(DiagnosticCode::UndefinedName, node,
               "`" + std::string(node.text) + "` is a type, not a value",
               "a type is used with a member: `" + std::string(node.text) + ".max`");
        return record(node, Ty::Error);
    }
    if (symbol == nullptr && module_->functions.count(std::string(node.text)) != 0) {
        report(DiagnosticCode::InvalidFunctionValue, node,
               "a named function is not a value: `" + std::string(node.text) + "`",
               "wrap it in a lambda, for example `int(a : int) { return " + std::string(node.text) +
                   "(a); }`");
        return record(node, Ty::Error);
    }
    if (symbol == nullptr) {
        std::string name(node.text);
        bool field = body_.currentClass != nullptr && !body_.staticContext &&
                     body_.currentClass->fieldIndex(name) >= 0;
        std::string hint = field ? "a field is reached with `this." + name + "`"
                                 : check_.members.staticMemberHint(body_.currentClass, name);
        report(DiagnosticCode::UndefinedName, node, "unknown name `" + name + "`", hint);
        return record(node, Ty::Error);
    }
    if (symbol->type.is(TyKind::Function) && !functionAllowed &&
        compilerMutation() != 78) { // mutation 78: a function value escapes
        report(DiagnosticCode::InvalidFunctionValue, node,
               "the function `" + std::string(node.text) +
                   "` can only be called or passed on as an argument",
               "it cannot be stored, returned or compared");
        return record(node, Ty::Error);
    }
    if (symbol->late && !symbol->assigned && compilerMutation() != 51) { // mutation 51
        report(DiagnosticCode::UninitializedVariable, node,
               "`" + std::string(node.text) + "` is read before it is assigned on every path",
               "assign it on every path before this point");
        // the type stays known, so the editor lists the members after `name.`; the error above
        // still refuses the program. mutation 1434: the type is lost
        return record(node, compilerMutation() == 1434 ? Ty(Ty::Error) : symbol->type);
    }
    return record(node, symbol->type);
}

// A call by name or through a member.
Ty ExpressionChecker::checkCallExpression(const SyntaxNode &node) {
    if (node.children[0]->kind == NodeKind::Member) {
        if (StructInfo *type = check_.members.classNamed(*node.children[0]->children[0]))
            return record(node, check_.calls.checkStaticCall(node, *type));
        Ty result = check_.members.checkMethodCall(node);
        if (node.children[0]->text == "onMessage" && result != Ty::Error) {
            auto channel = program_.types.find(node.children[0]->children[0]);
            if (channel != program_.types.end() && isChannelTy(channel->second))
                check_.threads.checkCallback(node);
        }
        return record(node, result);
    }
    return record(node, check_.calls.checkCall(node));
}

// A lambda is a value only as a direct call argument (DECISIONS.md L-5.3).
Ty ExpressionChecker::checkLambdaExpression(const SyntaxNode &node, bool functionAllowed) {
    if (functionAllowed)
        return check_.calls.checkLambda(node);
    report(DiagnosticCode::InvalidFunctionValue, node,
           "a lambda can only be written as an argument of a call",
           "it cannot be stored, returned or kept in a field");
    return record(node, Ty::Error);
}

Ty ExpressionChecker::checkValue(const SyntaxNode &node, Ty hint) {
    Ty type = checkExpression(node, hint);
    if (type == Ty::Void) {
        report(DiagnosticCode::VoidValueUsed, node, "a void call has no value to use");
        return record(node, Ty::Error);
    }
    return type;
}

void ExpressionChecker::checkCondition(const SyntaxNode &node) {
    Ty type = checkValue(node, Ty::Bool);
    if (type != Ty::Bool && type != Ty::Error)
        report(DiagnosticCode::ConditionNotBool, node,
               "a condition must be bool, found " + std::string(tyName(type)),
               "write the comparison explicitly, for example `x != 0`");
}

// The result type of `left op right` once both operand types are known and equal.
Ty ExpressionChecker::binaryResult(const SyntaxNode &node, const std::string &op, Ty left,
                                   Ty right) {
    if (left == Ty::Error || right == Ty::Error)
        return Ty::Error;
    if (left != right) {
        report(DiagnosticCode::TypeMismatch, node,
               "operator `" + op + "` needs operands of the same type, found " + tyName(left) +
                   " and " + tyName(right),
               "convert one side explicitly with `as`");
        return Ty::Error;
    }
    auto invalid = [&]() {
        report(DiagnosticCode::InvalidOperandType, node,
               "operator `" + op + "` cannot be applied to " + std::string(tyName(left)));
        return Ty::Error;
    };
    if (left.is(TyKind::TypeParameter)) { // DECISIONS.md L-7.10: only what the constraint allows
        bool ordering = op == "<" || op == "<=" || op == ">" || op == ">=";
        bool equality = op == "==" || op == "!=";
        auto needed = ordering ? TypeParameterInfo::Constraint::Comparable
                               : TypeParameterInfo::Constraint::Equatable;
        if ((ordering || equality) &&
            (TypeResolver::satisfies(left, needed) || compilerMutation() == 94))
            return Ty::Bool; // mutation 94: no constraint needed
        report(DiagnosticCode::InvalidOperandType, node,
               "operator `" + op + "` cannot be applied to " + tyName(left),
               ordering || equality ? "declare `" + tyName(left) + " : " +
                                          (ordering ? "Comparable" : "Equatable") + "`"
                                    : "a type parameter only supports what its constraint gives");
        return Ty::Error;
    }
    Ty result = binaryOperatorResult(op, left);
    return result == Ty::Error ? invalid() : result;
}

// Largest magnitude an integer type holds; `negated` allows -2^(n-1) for signed types.
Ty ExpressionChecker::checkIntegerLiteral(const SyntaxNode &node, Ty hint, bool negated) {
    Ty type = integerLiteralType(hint);
    if (rejectsIntegerLiteral(hint)) {
        report(DiagnosticCode::TypeMismatch, node,
               "an integer literal cannot be used as " + std::string(tyName(hint)),
               "write a fractional literal such as `5.0`");
        return Ty::Error;
    }
    if (node.wide && type != Ty::Decimal) {
        report(DiagnosticCode::NumberTooLarge, node,
               "number too large (maximum 18446744073709551615)");
        return Ty::Error;
    }
    if (!literalFits(type, node.integerValue, negated)) {
        report(DiagnosticCode::LiteralOutOfRange, node,
               "the literal " + std::string(negated ? "-" : "") + std::string(node.text) +
                   " does not fit " + tyName(type),
               "use a wider type or `as`");
        return Ty::Error;
    }
    return type;
}

// K-138: never rounded; a fraction of more than 18 digits and a value outside the range are
// errors.
Ty ExpressionChecker::checkDecimalLiteral(const SyntaxNode &node, bool negated) {
    __int128 raw = 0;
    decimal::Parse result = decimalLiteral(node, negated, raw);
    if (result == decimal::Parse::Ok)
        return Ty::Decimal;
    std::string literal = (negated ? "-" : "") + std::string(node.text);
    if (result == decimal::Parse::Precision && compilerMutation() == 334) {
        return Ty::Decimal; // mutation 334: too many digits are accepted
    } else if (result == decimal::Parse::Precision) {
        report(DiagnosticCode::LiteralOutOfRange, node,
               "the literal " + literal + " has more than 18 digits after the point",
               "write at most 18 digits after the point");
    } else {
        report(DiagnosticCode::LiteralOutOfRange, node,
               "the literal " + literal + " does not fit decimal",
               "a decimal reaches " + decimal::format(static_cast<__int128>(
                                          ~(static_cast<unsigned __int128>(1) << 127))));
    }
    return Ty::Error;
}

Ty ExpressionChecker::checkUnary(const SyntaxNode &node, Ty hint) {
    const SyntaxNode &operand = *node.children[0];
    if (node.text == "-" && operand.kind == NodeKind::Integer) {
        Ty type = checkIntegerLiteral(operand, hint, true);
        record(operand, type);
        return type;
    }
    if (node.text == "-" && operand.kind == NodeKind::Double && hint == Ty::Decimal) {
        Ty type = checkDecimalLiteral(operand, true); // the smallest value has no positive twin
        record(operand, type);
        return type;
    }
    if (node.text == "!") {
        Ty type = checkValue(operand, Ty::Bool);
        if (type != Ty::Bool && type != Ty::Error)
            report(DiagnosticCode::InvalidOperandType, node,
                   "operator `!` needs a bool operand, found " + std::string(tyName(type)));
        return type == Ty::Bool ? Ty::Bool : Ty::Error;
    }
    Ty type = checkValue(operand, hint);
    if (type == Ty::Error)
        return Ty::Error;
    if (node.text == "-" && !canNegate(type)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "operator `-` cannot be applied to " + std::string(tyName(type)),
               "negation needs a signed integer, double or decimal");
        return Ty::Error;
    }
    if (node.text == "~" && !canComplement(type)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "operator `~` needs an integer operand, found " + std::string(tyName(type)));
        return Ty::Error;
    }
    return type;
}

Ty ExpressionChecker::checkBinary(const SyntaxNode &node, Ty hint) {
    std::string op(node.text);
    const SyntaxNode &left = *node.children[0];
    const SyntaxNode &right = *node.children[1];
    bool comparison =
        op == "<" || op == "<=" || op == ">" || op == ">=" || op == "==" || op == "!=";
    bool logical = op == "&&" || op == "||";
    // Context for literals: arithmetic passes the outer hint, comparisons and logic none/bool.
    Ty operandHint = logical ? Ty::Bool : comparison ? Ty::Error : hint;
    Ty leftType = Ty::Error, rightType = Ty::Error;
    if (isLiteralLike(left) && !isLiteralLike(right)) {
        rightType = checkValue(right, operandHint);
        leftType = checkValue(left, rightType == Ty::Error ? operandHint : rightType);
    } else {
        leftType = checkValue(left, operandHint);
        rightType = checkValue(right, leftType == Ty::Error ? operandHint : leftType);
    }
    return binaryResult(node, op, leftType, rightType);
}

// The type a wide literal under `as` is read as; `Error`: no context, as before.
Ty ExpressionChecker::wideCastContext(const SyntaxNode &node) {
    const SyntaxNode &operand = *node.children[0];
    if (!node.text.empty() || !CallChecker::isWideLiteral(operand) ||
        compilerMutation() == 1017) // mutation 1017: the literal is an `int` under `as`
        return Ty::Error;
    std::string_view target = node.children[1]->text;
    if (target == "uint")
        return Ty::Uint;
    if (target == "long")
        return Ty::Long;
    if (target == "ulong")
        return Ty::Ulong;
    if (target != "double")
        return Ty::Error;
    const SyntaxNode *literal = &operand;
    bool negated = false;
    while (literal->kind == NodeKind::Paren || literal->kind == NodeKind::Unary) {
        negated = negated || literal->kind == NodeKind::Unary;
        literal = literal->children[0];
    }
    bool onlyUlong = !negated && !literalFits(Ty::Long, literal->integerValue, false) &&
                     compilerMutation() != 1018; // mutation 1018: always `long`
    return onlyUlong ? Ty::Ulong : Ty::Long;
}

// Every source x target x mode cell is decided by castRule (CastRules.cpp, #332 step 3).
Ty ExpressionChecker::checkCast(const SyntaxNode &node) {
    // K-138: `19.90 as decimal` reads the literal exactly. Only a decimal target is a context
    // (L-2.5: the operand of `as` has none otherwise).
    bool exact = isLiteralLike(*node.children[0]) && node.children[1]->text == "decimal" &&
                 compilerMutation() != 333; // mutation 333: the literal is a double first
    // A literal that `int` cannot hold is read by the target in the same way, when the cast has no
    // mode (`uint`, `long`, `ulong`). A `double` takes it as a `long`, or as a `ulong` when only
    // that holds it.
    Ty context = exact ? Ty::Decimal : wideCastContext(node);
    Ty source = checkValue(*node.children[0], context);
    Ty target = types_.resolveType(*node.children[1]);
    if (source == Ty::Error || target == Ty::Error)
        return Ty::Error;
    CastRule rule = castRule(source, target, node.text);
    if (rule.action != CastAction::Invalid)
        return target;
    report(rule.badMode ? DiagnosticCode::InvalidCastMode : DiagnosticCode::InvalidCast, node,
           rule.message, rule.hint);
    return Ty::Error;
}

} // namespace saqut::compiler
