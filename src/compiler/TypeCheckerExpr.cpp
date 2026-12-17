// Type checker: expressions (issue #312). Every expression node gets its type recorded; a bare
// numeric literal takes the type of its context (the `hint`), an unconstrained one is int/double.
#include "compiler/CastRules.h"
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

#include <cstdint>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

Ty TypeChecker::record(const SyntaxNode &node, Ty type) {
    program_.types[&node] = type;
    return type;
}

bool TypeChecker::isLiteralLike(const SyntaxNode &node) {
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

Ty TypeChecker::checkValue(const SyntaxNode &node, Ty hint) {
    Ty type = checkExpression(node, hint);
    if (type == Ty::Void) {
        report(DiagnosticCode::VoidValueUsed, node, "a void call has no value to use");
        return record(node, Ty::Error);
    }
    return type;
}

// Largest magnitude an integer type holds; `negated` allows -2^(n-1) for signed types.
Ty TypeChecker::checkIntegerLiteral(const SyntaxNode &node, Ty hint, bool negated) {
    Ty type = isIntegerTy(hint) ? hint : Ty::Int;
    unsigned bits = bitsOf(type);
    uint64_t magnitude = node.integerValue;
    uint64_t limit = 0;
    if (isSignedIntegerTy(type))
        limit = negated ? uint64_t(1) << (bits - 1) : (uint64_t(1) << (bits - 1)) - 1;
    else
        limit = bits == 64 ? UINT64_MAX : (uint64_t(1) << bits) - 1;
    if (!isIntegerTy(hint) && hint != Ty::Error && hint != Ty::Void && isNumericTy(hint)) {
        report(DiagnosticCode::TypeMismatch, node,
               "an integer literal cannot be used as " + std::string(tyName(hint)),
               "write a fractional literal such as `5.0`");
        return Ty::Error;
    }
    if ((negated && !isSignedIntegerTy(type)) || (magnitude > limit && compilerMutation() != 20)) {
        report(DiagnosticCode::LiteralOutOfRange, node,
               "the literal " + std::string(negated ? "-" : "") + std::string(node.text) +
                   " does not fit " + tyName(type),
               "use a wider type or `as`");
        return Ty::Error;
    }
    return type;
}

Ty TypeChecker::checkExpression(const SyntaxNode &node, Ty outerHint) {
    // A literal or an arithmetic result written where an opt<T> is expected is a T (`null` and the
    // value-producing forms keep the opt hint).
    Ty hint = outerHint.is(TyKind::Result) ? outerHint.element() : outerHint;
    hint = hint.is(TyKind::Optional) ? hint.element() : hint;
    switch (node.kind) {
    case NodeKind::Integer:
        return record(node, checkIntegerLiteral(node, hint, false));
    case NodeKind::Double:
        if (isIntegerTy(hint)) {
            report(DiagnosticCode::TypeMismatch, node,
                   "a fractional literal cannot be used as " + std::string(tyName(hint)));
            return record(node, Ty::Error);
        }
        return record(node, Ty::Double);
    case NodeKind::String:
        return record(node, Ty::String);
    case NodeKind::Bool:
        return record(node, Ty::Bool);
    case NodeKind::Paren:
        return record(node, checkExpression(*node.children[0], hint));
    case NodeKind::Name: {
        const Symbol *symbol = lookup(std::string(node.text));
        const ConstantInfo *constant =
            symbol == nullptr ? findConstant(std::string(node.text)) : nullptr;
        if (constant != nullptr) { // a module-level const: the emitter inlines its literal
            program_.constantReads[&node] = constant;
            return record(node, constant->type);
        }
        if (symbol == nullptr && typeKeyword(std::string(node.text)) != Ty::Error) {
            report(DiagnosticCode::UndefinedName, node,
                   "`" + std::string(node.text) + "` is a type, not a value",
                   "a type is used with a member: `" + std::string(node.text) + ".max`");
            return record(node, Ty::Error);
        }
        if (symbol == nullptr) {
            report(DiagnosticCode::UndefinedName, node,
                   "unknown name `" + std::string(node.text) + "`");
            return record(node, Ty::Error);
        }
        if (symbol->late && !symbol->assigned && compilerMutation() != 51) { // mutation 51
            report(DiagnosticCode::UninitializedVariable, node,
                   "`" + std::string(node.text) + "` is read before it is assigned on every path",
                   "assign it on every path before this point");
            return record(node, Ty::Error);
        }
        return record(node, symbol->type);
    }
    case NodeKind::Unary:
        return record(node, checkUnary(node, hint));
    case NodeKind::Binary:
        if (node.text == "??")
            return record(node, checkCoalesce(node, outerHint));
        if ((node.text == "==" || node.text == "!=") &&
            (node.children[0]->kind == NodeKind::Null || node.children[1]->kind == NodeKind::Null))
            return record(node, checkNullComparison(node));
        return record(node, checkBinary(node, hint));
    case NodeKind::IfExpression:
        return record(node, checkIfExpression(node, outerHint));
    case NodeKind::SwitchExpression:
        return record(node, checkSwitchExpression(node, outerHint));
    case NodeKind::Else:
        return record(node, checkElseBlock(node, outerHint));
    case NodeKind::Catch:
        return record(node, checkCatch(node, outerHint));
    case NodeKind::Propagate:
        return record(node, checkPropagate(node));
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return record(node, checkLoopExpression(node, outerHint));
    case NodeKind::Cast:
        return record(node, checkCast(node));
    case NodeKind::Call:
        if (node.children[0]->kind == NodeKind::Member)
            return record(node, checkMethodCall(node));
        return record(node, checkCall(node));
    case NodeKind::ArrayLiteral:
        return record(node, checkArrayLiteral(node, hint));
    case NodeKind::StructLiteral:
        return record(node, checkStructLiteral(node, hint));
    case NodeKind::Index:
        return record(node, checkIndex(node));
    case NodeKind::Member:
        return record(node, checkMember(node));
    case NodeKind::ErrorExpression:
        return record(node, Ty::Error); // the parser already reported it
    case NodeKind::Null: // `return null;` in a Result<opt<T>> function is a success holding null
        return record(
            node, checkNull(node, outerHint.is(TyKind::Result) ? outerHint.element() : outerHint));
    default:
        report(DiagnosticCode::NotSupportedYet, node, "this expression form is not supported yet");
        return record(node, Ty::Error);
    }
}

Ty TypeChecker::checkUnary(const SyntaxNode &node, Ty hint) {
    const SyntaxNode &operand = *node.children[0];
    if (node.text == "-" && operand.kind == NodeKind::Integer) {
        Ty type = checkIntegerLiteral(operand, hint, true);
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
    if (node.text == "-" && !(isSignedIntegerTy(type) || type == Ty::Double)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "operator `-` cannot be applied to " + std::string(tyName(type)),
               "negation needs a signed integer or double");
        return Ty::Error;
    }
    if (node.text == "~" && !isIntegerTy(type)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "operator `~` needs an integer operand, found " + std::string(tyName(type)));
        return Ty::Error;
    }
    return type;
}

// The result type of `left op right` once both operand types are known and equal.
Ty TypeChecker::binaryResult(const SyntaxNode &node, const std::string &op, Ty left, Ty right) {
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
    if (op == "+")
        return (isNumericTy(left) || left == Ty::String) ? left : invalid();
    if (op == "-" || op == "*" || op == "/" || op == "%")
        return isNumericTy(left) ? left : invalid();
    if (op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>")
        return isIntegerTy(left) ? left : invalid();
    if (op == "<" || op == "<=" || op == ">" || op == ">=")
        return isNumericTy(left) ? Ty::Bool : invalid();
    if (op == "==" || op == "!=")
        return (isNumericTy(left) || left == Ty::Bool || left == Ty::String ||
                left.is(TyKind::Enum))
                   ? Ty::Bool
                   : invalid();
    if (op == "&&" || op == "||")
        return left == Ty::Bool ? Ty::Bool : invalid();
    return invalid();
}

Ty TypeChecker::checkBinary(const SyntaxNode &node, Ty hint) {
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

// Every source x target x mode cell is decided by castRule (CastRules.cpp, #332 step 3).
Ty TypeChecker::checkCast(const SyntaxNode &node) {
    Ty source = checkValue(*node.children[0], Ty::Error);
    Ty target = resolveType(*node.children[1]);
    if (source == Ty::Error || target == Ty::Error)
        return Ty::Error;
    CastRule rule = castRule(source, target, node.text);
    if (rule.action != CastAction::Invalid)
        return target;
    report(rule.badMode ? DiagnosticCode::InvalidCastMode : DiagnosticCode::InvalidCast, node,
           rule.message, rule.hint);
    return Ty::Error;
}

Ty TypeChecker::checkPrint(const SyntaxNode &node) {
    size_t argumentCount = node.children.size() - 1;
    if (argumentCount != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "print takes exactly one argument, found " + std::to_string(argumentCount),
               "available: print(string), print(int)");
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty type = checkValue(*node.children[1], Ty::Error);
    if (type == Ty::Error)
        return Ty::Error;
    for (auto &builtin : program_.builtins) {
        if (builtin->parameters[0] == type) {
            program_.callTargets[&node] = builtin.get();
            return Ty::Void;
        }
    }
    report(DiagnosticCode::NoMatchingOverload, node,
           "no matching overload for print(" + std::string(tyName(type)) +
               "); available: print(string), print(int)",
           "convert explicitly, for example `print(value as int)`");
    return Ty::Error;
}

// A call of an overloaded name (#309 round 7): the arguments are typed without context (a bare
// literal is int / double), then exactly one candidate must have exactly these parameter types.
Ty TypeChecker::checkOverloadedCall(const SyntaxNode &node,
                                    const std::vector<FunctionInfo *> &overloads) {
    std::string name(node.children[0]->text);
    std::vector<Ty> arguments;
    for (size_t i = 1; i < node.children.size(); ++i)
        arguments.push_back(checkValue(*node.children[i], Ty::Error));
    for (Ty argument : arguments)
        if (argument == Ty::Error)
            return Ty::Error;
    std::vector<FunctionInfo *> matches;
    for (FunctionInfo *candidate : overloads) {
        bool same = candidate->parameters == arguments;
        if (compilerMutation() == 63 && candidate->parameters.size() == arguments.size())
            same = true; // mutation 63: any candidate with the right count is taken
        if (same)
            matches.push_back(candidate);
    }
    auto signature = [&](const std::vector<Ty> &types) {
        std::string text = name + "(";
        for (size_t i = 0; i < types.size(); ++i)
            text += (i == 0 ? "" : ", ") + tyName(types[i]);
        return text + ")";
    };
    std::string available;
    for (const FunctionInfo *candidate : overloads)
        available += (available.empty() ? "" : ", ") + signature(candidate->parameters);
    if (matches.empty()) {
        report(DiagnosticCode::NoMatchingOverload, node,
               "no matching overload for " + signature(arguments) + "; available: " + available,
               "convert explicitly, for example `5 as long`");
        return Ty::Error;
    }
    if (matches.size() > 1) {
        report(DiagnosticCode::NoMatchingOverload, node,
               "ambiguous call " + signature(arguments) + "; candidates: " + available);
        return Ty::Error;
    }
    program_.callTargets[&node] = matches.front();
    return matches.front()->returnType;
}

Ty TypeChecker::checkCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    if (callee.kind != NodeKind::Name) {
        report(DiagnosticCode::NotSupportedYet, callee,
               "only direct calls of named functions are supported yet");
        return Ty::Error;
    }
    for (size_t i = 1; i < node.children.size(); ++i) {
        NodeKind kind = node.children[i]->kind;
        if (kind == NodeKind::MoveArgument || kind == NodeKind::CopyArgument) {
            report(DiagnosticCode::NotSupportedYet, *node.children[i],
                   "`move`/`copy` arguments are not supported yet");
            return Ty::Error;
        }
    }
    std::string name(callee.text);
    if (name == "print")
        return checkPrint(node);
    if (name == "Error" && module_->functions.count(name) == 0) // the built-in Error
        return checkErrorCall(node);
    auto it = module_->functions.find(name);
    if (it == module_->functions.end()) {
        report(DiagnosticCode::UndefinedFunction, callee, "unknown function `" + name + "`");
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    if (it->second.size() > 1)
        return checkOverloadedCall(node, it->second);
    FunctionInfo &target = *it->second.front();
    size_t argumentCount = node.children.size() - 1;
    if (argumentCount != target.parameters.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "function `" + name + "` takes " + std::to_string(target.parameters.size()) +
                   " argument(s), found " + std::to_string(argumentCount));
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    for (size_t i = 0; i < argumentCount; ++i) {
        Ty expected = target.parameters[i];
        Ty actual = checkValue(*node.children[i + 1], expected);
        if (actual != Ty::Error && expected != Ty::Error && !accepts(expected, actual))
            report(DiagnosticCode::TypeMismatch, *node.children[i + 1],
                   "argument " + std::to_string(i + 1) + " of `" + name + "`: expected " +
                       tyName(expected) + ", found " + tyName(actual));
    }
    program_.callTargets[&node] = &target;
    return target.returnType;
}

} // namespace saqut::compiler
