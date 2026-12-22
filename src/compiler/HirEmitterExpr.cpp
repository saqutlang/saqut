// HIR generation: expressions (issue #312). Every temporary is block-local: before control flow
// splits (`&&`, `||`) the operands emitted so far are spilled into hidden variables.
#include "compiler/HirEmitter.h"
#include "frontend/Lexer.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

Ty HirEmitter::typeOf(const SyntaxNode &node) const { return concrete(program_.types.at(&node)); }

// A call anywhere inside: it may change what an earlier operand borrowed (rule 2).
// A lambda's body runs later, not where the lambda is written: it is not searched.
static bool containsCall(const SyntaxNode &node) {
    if (node.kind == NodeKind::Lambda)
        return false;
    if (node.kind == NodeKind::Call)
        return true;
    for (const SyntaxNode *child : node.children)
        if (containsCall(*child))
            return true;
    return false;
}

bool HirEmitter::mayBranch(const SyntaxNode &node) const {
    if (node.kind == NodeKind::Lambda)
        return false;
    // the forms emitted in line with a check or a loop: `channel<T>(n)` (a negative capacity
    // panics), `T.create(..)` and `E.from(n)`
    if (node.kind == NodeKind::New && isChannelTy(typeOf(node)))
        return true;
    if (node.kind == NodeKind::Call && node.children[0]->kind == NodeKind::Member) {
        auto builtin = program_.builtinMembers.find(node.children[0]);
        if (builtin != program_.builtinMembers.end() &&
            (builtin->second == BuiltinMember::TypeCreate ||
             builtin->second == BuiltinMember::EnumFrom))
            return true;
    }
    if (node.kind == NodeKind::Binary && (node.text == "&&" || node.text == "||"))
        return true;
    // every value form that opens blocks of its own: `??`, `else`, `catch`, `x?`, value
    // if/switch/loops (mutation 140: only the short-circuit operators split, the others leave an
    // operand in a dead block)
    if (compilerMutation() != 140) {
        if (node.kind == NodeKind::Binary && node.text == "??")
            return true;
        switch (node.kind) {
        case NodeKind::Else:
        case NodeKind::Catch:
        case NodeKind::Propagate:
        case NodeKind::IfExpression:
        case NodeKind::SwitchExpression:
        case NodeKind::WhileExpression:
        case NodeKind::ForExpression:
        case NodeKind::ForEachExpression:
            return true;
        default:
            break;
        }
    }
    for (const SyntaxNode *child : node.children)
        if (mayBranch(*child))
            return true;
    return false;
}

// Left-to-right evaluation. A value computed before an operand that may split the block is spilled;
// one borrowed out of a container is retained before an operand with a call (rule 2).
std::vector<HirEmitter::Val>
HirEmitter::emitOperands(const std::vector<const SyntaxNode *> &nodes) {
    std::vector<Val> values;
    bool spilled = false;
    for (const SyntaxNode *node : nodes) {
        // A function value (a lambda or a function-typed name) has no side effect and is
        // stack-bound, so it can never be spilled into a $variable: it is made after the others.
        if (typeOf(*node).is(TyKind::Function)) {
            values.push_back({});
            continue;
        }
        if (containsCall(*node))
            for (Val &earlier : values)
                earlier = retainIfFromContainer(earlier, 41, 59); // mutations 41/59: rule 2
        if (mayBranch(*node)) {
            for (Val &earlier : values)
                earlier = spill(earlier);
            spilled = true;
        }
        values.push_back(emitExpression(*node));
    }
    if (spilled) // a boxed spill slot is read back in the block where the operands are used
        for (Val &value : values)
            if (value.value != nullptr && value.value->vkind == hir::ValueKind::Var &&
                state_.boxed.count(static_cast<hir::Var *>(value.value)) != 0)
                value.value = builder_.optUnwrap(hirType(value.type), value.value);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (typeOf(*nodes[i]).is(TyKind::Function))
            values[i] = emitExpression(*nodes[i]);
    return values;
}

HirEmitter::Val HirEmitter::emitExpression(const SyntaxNode &node) {
    Val value = emitExpressionKind(node);
    return state_.lockDepth > 0 ? leaveProtected(node, value) : value;
}

HirEmitter::Val HirEmitter::emitExpressionKind(const SyntaxNode &node) {
    locate(node);
    Ty type = typeOf(node);
    switch (node.kind) {
    case NodeKind::CopyArgument:
        return emitCopy(node);
    case NodeKind::ShareArgument:
    case NodeKind::MoveArgument:
        return emitExpression(*node.children[0]);
    case NodeKind::Integer: {
        hir::Type *hirT = hirType(type);
        if (isSignedIntegerTy(type))
            return {builder_.constSigned(hirT, static_cast<int64_t>(node.integerValue)), Own::Plain,
                    type};
        return {builder_.constInt(hirT, node.integerValue), Own::Plain, type};
    }
    case NodeKind::Double:
        return {builder_.constFloat(hirType(Ty::Double), node.doubleValue), Own::Plain, type};
    case NodeKind::Bool:
        return {builder_.constBool(node.text == "true"), Own::Plain, type};
    case NodeKind::String: {
        hir::Instruction *literal = builder_.stringConst(frontend::decodeStringLiteral(node.text));
        return {literal, Own::Borrowed,
                type}; // an immortal literal: nobody owns it, retain/release are no-ops
    }
    case NodeKind::Name: {
        auto constant = program_.valueReads.find(&node);
        if (constant != program_.valueReads.end()) {
            if (constant->second->inlined) // a literal const is its literal
                return emitExpression(*constant->second->value);
            return readGlobal(*constant->second);
        }
        Val value = readBinding(*findBinding(std::string(node.text)));
        // A lambda may assign this variable during a later call of the same expression: the read
        // is taken now (a $variable operand would be read only at its use), and a borrowed one
        // follows rules 1 and 2 like a container element.
        if (program_.sharedReads.count(&node) != 0) {
            if (value.value->vkind == hir::ValueKind::Var && compilerMutation() != 83)
                value.value = aliasOf(value.type, value.value, "read"); // mutation 83
            value.fromContainer = value.own == Own::Borrowed;
        }
        return value;
    }
    case NodeKind::Lambda:
        return emitLambda(node);
    case NodeKind::This:
        return emitThis(node);
    case NodeKind::New:
        return emitNew(node);
    case NodeKind::Paren:
    case NodeKind::SpreadArgument: // `f(...array)`: the array itself (packVariadic)
        return emitExpression(*node.children[0]);
    case NodeKind::Unary:
        return emitUnary(node);
    case NodeKind::Binary:
        if (node.text == "&&" || node.text == "||")
            return emitLogical(node);
        if (node.text == "??" && typeOf(*node.children[0]).is(TyKind::Result))
            return emitResultChoice(node, false);
        if (node.text == "??")
            return emitOptionalChoice(node, false);
        if (node.children[0]->kind == NodeKind::Null || node.children[1]->kind == NodeKind::Null)
            return emitNullComparison(node);
        return emitBinary(node);
    case NodeKind::Null:
        return emitNull(node);
    case NodeKind::Else:
        return emitOptionalChoice(node, true);
    case NodeKind::Catch:
        return emitResultChoice(node, true);
    case NodeKind::Propagate:
        return emitPropagate(node);
    case NodeKind::IfExpression:
        return emitIfExpression(node);
    case NodeKind::SwitchExpression:
        return emitSwitchExpression(node);
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return emitLoopExpression(node);
    case NodeKind::Cast:
        return emitCast(node);
    case NodeKind::Call:
        if (node.children[0]->kind == NodeKind::Member)
            return emitMethodCall(node);
        return emitCall(node);
    case NodeKind::ArrayLiteral:
        return emitArrayLiteral(node);
    case NodeKind::StructLiteral:
        return emitStructLiteral(node);
    case NodeKind::Index:
        return emitIndex(node);
    case NodeKind::Member:
        if (program_.fieldIndices.count(&node) != 0)
            return emitFieldRead(node);
        return emitMember(node);
    default:
        throw std::logic_error("HirEmitter: unsupported expression reached the emitter");
    }
}

HirEmitter::Val HirEmitter::emitUnary(const SyntaxNode &node) {
    const SyntaxNode &operand = *node.children[0];
    Ty type = typeOf(node);
    hir::Type *hirT = hirType(type);
    if (node.text == "-" && operand.kind == NodeKind::Integer) {
        // `-5` is one constant (so -2147483648 fits int); the unsigned subtraction avoids UB at
        // INT64_MIN
        uint64_t magnitude = operand.integerValue;
        int64_t value = compilerMutation() == 28
                            ? static_cast<int64_t>(magnitude) // mutation 28: sign lost
                            : static_cast<int64_t>(0 - magnitude);
        return {builder_.constSigned(hirT, value), Own::Plain, type};
    }
    Val value = emitExpression(operand);
    if (node.text == "-")
        return {builder_.negate(hirT, value.value), Own::Plain, type};
    if (node.text == "!")
        return {builder_.unary(Op::Not, hirT, value.value), Own::Plain, type};
    return {builder_.bitNot(hirT, value.value), Own::Plain, type};
}

// Short-circuit `&&` / `||`: the result lives in a hidden bool variable that both paths write.
HirEmitter::Val HirEmitter::emitLogical(const SyntaxNode &node) {
    bool isAnd = node.text == "&&";
    hir::Type *boolT = hirType(Ty::Bool);
    Val left = emitExpression(*node.children[0]);
    hir::Var *result =
        builder_.declareVariable(boolT, uniqueName("logic"), builder_.constZero(boolT));
    builder_.markVariableArtificial(result);
    builder_.assignTo(builder_.copy(boolT, left.value), result);
    hir::Block *rhs = builder_.declareBlock(uniqueName("rhs"));
    hir::Block *end = builder_.declareBlock(uniqueName("logic.end"));
    hir::Value *condition = result;
    if (compilerMutation() == 22) // mutation 22: no short circuit, the right side always runs
        condition = builder_.constBool(true);
    if (isAnd || compilerMutation() == 22)
        builder_.condBr(condition, rhs, end);
    else
        builder_.condBr(condition, end, rhs);
    startBlock(rhs);
    Val right = emitExpression(*node.children[1]);
    builder_.assignTo(builder_.copy(boolT, right.value), result);
    builder_.br(end);
    startBlock(end);
    return {result, Own::Plain, Ty::Bool};
}

HirEmitter::Val HirEmitter::applyBinary(const std::string &op, Ty operandType, const Val &left,
                                        const Val &right) {
    hir::Type *operandT = hirType(operandType);
    if (operandType == Ty::String) {
        if (op == "+")
            return {builder_.stringConcat(left.value, right.value), Own::Owned, Ty::String};
        if (op != "==" && op != "!=") { // K-91: byte order, std `compareStrings` gives <0, 0, >0
            hir::Type *intT = hirType(Ty::Int);
            hir::Value *order =
                builder_.call(standardFunction("compareStrings"), {left.value, right.value});
            static const std::unordered_map<std::string, Op> ordering = {
                {"<", Op::Lt}, {"<=", Op::Le}, {">", Op::Gt}, {">=", Op::Ge}};
            Op chosen = ordering.at(op);
            if (compilerMutation() == 143 &&
                chosen == Op::Lt) // mutation 143: `<` of strings is `<=`
                chosen = Op::Le;
            return {builder_.compare(chosen, intT, order, builder_.constSigned(intT, 0)),
                    Own::Plain, Ty::Bool};
        }
        hir::Instruction *equal = builder_.stringEq(left.value, right.value);
        if (op == "==")
            return {equal, Own::Plain, Ty::Bool};
        return {builder_.unary(Op::Not, hirType(Ty::Bool), equal), Own::Plain, Ty::Bool};
    }
    static const std::unordered_map<std::string, Op> arithmetic = {
        {"+", Op::Add}, {"-", Op::Sub}, {"*", Op::Mul}, {"/", Op::Div},  {"%", Op::Rem},
        {"&", Op::And}, {"|", Op::Or},  {"^", Op::Xor}, {"<<", Op::Shl}, {">>", Op::Shr}};
    static const std::unordered_map<std::string, Op> comparison = {{"==", Op::Eq}, {"!=", Op::Ne},
                                                                   {"<", Op::Lt},  {"<=", Op::Le},
                                                                   {">", Op::Gt},  {">=", Op::Ge}};
    auto arithmeticOp = arithmetic.find(op);
    if (arithmeticOp != arithmetic.end())
        return {builder_.binary(arithmeticOp->second, operandT, left.value, right.value),
                Own::Plain, operandType};
    Op compareOp = comparison.at(op);
    if (compilerMutation() == 25 && compareOp == Op::Lt) // mutation 25: `<` becomes `<=`
        compareOp = Op::Le;
    return {builder_.compare(compareOp, operandT, left.value, right.value), Own::Plain, Ty::Bool};
}

HirEmitter::Val HirEmitter::emitBinary(const SyntaxNode &node) {
    std::vector<Val> operands = emitOperands({node.children[0], node.children[1]});
    locate(node);
    Val result =
        applyBinary(std::string(node.text), typeOf(*node.children[0]), operands[0], operands[1]);
    if (compilerMutation() != 9) // mutation 9: owned operand temporaries leak
        for (const Val &operand : operands)
            releaseIfOwned(operand);
    return result;
}

// DECISIONS.md L-4.7: the arguments after the fixed ones become one new array (owned, released
// after the call like any owned argument); `...array` passes that array itself.
void HirEmitter::packVariadic(const FunctionInfo &target,
                              const std::vector<const SyntaxNode *> &argumentNodes,
                              std::vector<Val> &arguments) {
    size_t fixed = target.parameters.size() - 1;
    bool spread =
        argumentNodes.size() == fixed + 1 && argumentNodes[fixed]->kind == NodeKind::SpreadArgument;
    if (spread)
        return;
    std::vector<Val> extra(arguments.begin() + static_cast<long>(fixed), arguments.end());
    arguments.resize(fixed);
    Val packed = arrayOf(extra, target.parameters.back());
    if (compilerMutation() == 76) // mutation 76: the packed array is never released (leak)
        packed.own = Own::Borrowed;
    arguments.push_back(packed);
}

HirEmitter::Val HirEmitter::emitCall(const SyntaxNode &node) {
    if (program_.errorCalls.count(&node) != 0)
        return emitErrorCall(node);
    if (program_.weakCalls.count(&node) != 0)
        return emitWeakCall(node);
    if (node.children[0]->kind == NodeKind::Super)
        return emitSuperCall(node);
    auto found = program_.callTargets.find(&node);
    if (found == program_.callTargets.end()) // a function-typed parameter (DECISIONS.md L-5.3)
        return emitLocalCall(node);
    std::vector<const SyntaxNode *> argumentNodes(node.children.begin() + 1, node.children.end());
    return emitCallTo(node, *found->second, argumentNodes);
}

// The call of `target` with the arguments written as `argumentNodes`: a call by name passes the
// call's own arguments; a std member call (`s.trim()`) passes the receiver first.
HirEmitter::Val HirEmitter::emitCallTo(const SyntaxNode &node, FunctionInfo &targetInfo,
                                       const std::vector<const SyntaxNode *> &argumentNodes) {
    FunctionInfo *target = &targetInfo;
    if (target->intrinsic != Intrinsic::None)
        return emitIntrinsic(node, *target, argumentNodes);
    TypeBindings callBindings; // a generic callee: its type arguments, concrete here
    if (!target->typeParameters.empty()) {
        const std::vector<Ty> &written = program_.typeArguments.at(&node);
        for (size_t i = 0; i < written.size(); ++i)
            callBindings.push_back({target->typeParameters[i], concrete(written[i])});
    }
    std::vector<Val> arguments = emitOperands(argumentNodes);
    if (target->typeMember) // K-89: the first parameter names the type, its value is never read
        arguments.insert(arguments.begin(),
                         Val{zeroValue(target->parameters[0]), Own::Plain, target->parameters[0]});
    if (target->variadic)
        packVariadic(*target, argumentNodes, arguments);
    for (size_t i = 0; i < arguments.size(); ++i) {
        // rule 1: a container element lives through the call
        arguments[i] = retainIfFromContainer(arguments[i], 40, 58); // mutations 40/58: rule 1
        arguments[i] = convertTo(arguments[i], substitute(target->parameters[i], callBindings));
    }
    // a method of an array that may be protected can store what it is given (`insert`, `fill`)
    if (state_.lockDepth > 0 && !arguments.empty() && concrete(arguments[0].type).is(TyKind::Array))
        for (size_t i = 1; i < arguments.size(); ++i)
            arguments[i] = enterProtected(arguments[0], arguments[i]);
    locate(node);
    Val result{nullptr, Own::Plain, target->returnType};
    if (target->builtin) {
        // TEMPORARY binding (#320 moves it to the native-function registry): print(int) widens to
        // i64.
        hir::Value *argument = arguments[0].value;
        hir::Type *parameter = hirType(target->parameters[0]);
        if (target->parameters[0] == Ty::Int) {
            parameter = hirType(Ty::Long);
            if (compilerMutation() != 26) // mutation 26: no widening (the verifier must reject it)
                argument = builder_.conv(hirType(Ty::Int), argument, parameter);
        }
        builder_.call(externFunction(target->externName, parameter), {argument});
    } else if (target->primitive) { // a hidden primitive: its C++ runtime function (K-73, K-78)
        std::vector<hir::Type *> parameterTypes;
        std::vector<hir::Value *> values;
        for (size_t i = 0; i < arguments.size(); ++i) {
            parameterTypes.push_back(hirType(target->parameters[i]));
            values.push_back(arguments[i].value);
        }
        hir::Instruction *call =
            hir::runtimeSignature(target->externName) != nullptr
                ? builder_.callRuntime(hirType(target->returnType), target->externName, values)
                : builder_.call(externFunction(target->externName, hirType(target->returnType),
                                               parameterTypes),
                                values);
        result = {call, isReferenceTy(target->returnType) ? Own::Owned : Own::Plain,
                  target->returnType};
    } else {
        std::vector<hir::Value *> values;
        for (const Val &argument : arguments)
            values.push_back(argument.value);
        hir::Function *callee =
            hirFunctions_.count(target) != 0 ? hirFunctions_.at(target) : nullptr;
        if (!callBindings.empty()) {
            std::vector<Ty> types;
            for (const auto &binding : callBindings)
                types.push_back(binding.second);
            callee = functionInstance(*target, types);
        }
        Ty returnType = substitute(target->returnType, callBindings);
        if (needsSite(*target)) // the std function reports its panics at this call
            for (hir::Value *site : siteArguments(node))
                values.push_back(site);
        // a temporary the callee borrows is listed for the length of the call
        std::vector<int> held;
        for (size_t i = 0; i < arguments.size(); ++i)
            if (arguments[i].own == Own::Owned && !callee->params[i]->owned &&
                outlivesSweep(substitute(target->parameters[i], callBindings)))
                held.push_back(roots_.hold(arguments[i].value));
        hir::Instruction *call = builder_.call(callee, values);
        result = {call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
        for (int slot : held)
            roots_.drop(slot);
    }
    if (compilerMutation() != 8) // mutation 8: owned argument temporaries leak
        for (const Val &argument : arguments)
            releaseIfOwned(argument);
    return result;
}

} // namespace saqut::compiler
