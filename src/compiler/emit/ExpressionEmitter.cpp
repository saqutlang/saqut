// ExpressionEmitter: see ExpressionEmitter.h.
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/check/NumericRules.h"
#include "compiler/emit/ArrayEmitter.h"
#include "compiler/emit/CallEmitter.h"
#include "compiler/emit/CastEmitter.h"
#include "compiler/emit/ChoiceEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/GlobalEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/MemberEmitter.h"
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/emit/OperatorEmitter.h"
#include "compiler/emit/PendingValues.h"
#include "compiler/emit/ResultEmitter.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/StructEmitter.h"
#include "compiler/emit/SwitchEmitter.h"
#include "compiler/emit/TransferEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "frontend/Lexer.h"
#include "support/CompilerMutation.h"

#include <cstdint>
#include <stdexcept>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;
using hir::Op;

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

Val ExpressionEmitter::emitExpression(const SyntaxNode &node) {
    Val value = emitExpressionKind(node);
    return state_.lockDepth > 0 ? lockGuard_.leaveProtected(node, value) : value;
}

Val ExpressionEmitter::emitExpressionKind(const SyntaxNode &node) {
    context_.locate(node);
    Ty type = context_.typeOf(node);
    switch (node.kind) {
    case NodeKind::CopyArgument:
        return transfers_.emitCopy(node);
    case NodeKind::ShareArgument:
    case NodeKind::MoveArgument:
        return emitExpression(*node.children[0]);
    case NodeKind::OutArgument: { // the value C is given first (ForeignEmitter writes it back)
        Ty value = type.is(TyKind::Optional) ? type.element() : type;
        // a handle is only written: the variable may have no value yet
        if (value.is(TyKind::Struct) && value.structInfo()->externHandle)
            return {types_.zeroValue(Ty::optionalOf(value)), Own::Plain, type};
        return emitExpression(*node.children[0]);
    }
    case NodeKind::Integer:
    case NodeKind::Double:
    case NodeKind::Bool:
    case NodeKind::String:
        return emitLiteral(node, type);
    case NodeKind::Name:
        return emitName(node);
    case NodeKind::Lambda:
        return lambdas_.emitLambda(node);
    case NodeKind::This:
        return objects_.emitThis(node);
    case NodeKind::New:
        return objects_.emitNew(node);
    case NodeKind::Paren:
    case NodeKind::SpreadArgument: // `f(...array)`: the array itself (packVariadic)
        return emitExpression(*node.children[0]);
    case NodeKind::Unary:
        return emitUnary(node);
    case NodeKind::Binary:
        return emitBinaryForm(node);
    case NodeKind::Null:
        return choices_.emitNull(node);
    case NodeKind::Else:
        return choices_.emitOptionalChoice(node, true);
    case NodeKind::Catch:
        return results_.emitResultChoice(node, true);
    case NodeKind::Propagate:
        return results_.emitPropagate(node);
    case NodeKind::IfExpression:
        return choices_.emitIfExpression(node);
    case NodeKind::SwitchExpression:
        return switches_.emitSwitchExpression(node);
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        return choices_.emitLoopExpression(node);
    case NodeKind::Cast:
        return casts_.emitCast(node);
    case NodeKind::Call:
        if (node.children[0]->kind == NodeKind::Member &&
            program_.staticMembers.count(node.children[0]) == 0) {
            auto builtin = program_.builtinMembers.find(node.children[0]);
            if (builtin != program_.builtinMembers.end() &&
                builtin->second == BuiltinMember::ForeignClose)
                return calls_.emitForeignClose(node);
            if (builtin != program_.builtinMembers.end() &&
                builtin->second == BuiltinMember::ForeignLoad)
                return calls_.emitForeignLoad(node);
            return members_.emitMethodCall(node);
        }
        return calls_.emitCall(node);
    case NodeKind::ArrayLiteral:
        return arrays_.emitArrayLiteral(node);
    case NodeKind::StructLiteral:
        return structs_.emitStructLiteral(node);
    case NodeKind::Index:
        return arrays_.emitIndex(node);
    case NodeKind::Member:
        if (program_.fieldIndices.count(&node) != 0)
            return structs_.emitFieldRead(node);
        if (program_.staticMembers.count(&node) != 0)
            return emitName(node);
        return members_.emitMember(node);
    default:
        throw std::logic_error("HirEmitter: unsupported expression reached the emitter");
    }
}

Val ExpressionEmitter::emitLiteral(const SyntaxNode &node, Ty type) {
    if (type == Ty::Decimal && (node.kind == NodeKind::Integer || node.kind == NodeKind::Double))
        return emitDecimalLiteral(node, false);
    switch (node.kind) {
    case NodeKind::Integer: {
        hir::Type *hirT = types_.hirType(type);
        if (isSignedIntegerTy(type))
            return {builder_.constSigned(hirT, static_cast<int64_t>(node.integerValue)), Own::Plain,
                    type};
        return {builder_.constInt(hirT, node.integerValue), Own::Plain, type};
    }
    case NodeKind::Double:
        return {builder_.constFloat(types_.hirType(Ty::Double), node.doubleValue), Own::Plain,
                type};
    case NodeKind::Bool:
        return {builder_.constBool(node.text == "true"), Own::Plain, type};
    case NodeKind::String: {
        hir::Instruction *literal = builder_.stringConst(frontend::decodeStringLiteral(node.text));
        return {literal, Own::Borrowed,
                type}; // an immortal literal: nobody owns it, retain/release are no-ops
    }
    default:
        throw std::logic_error("HirEmitter: not a literal");
    }
}

// The value the checker read (check/NumericRules.h): one exact constant.
Val ExpressionEmitter::emitDecimalLiteral(const SyntaxNode &literal, bool negated) {
    __int128 raw = 0;
    decimalLiteral(literal, negated, raw);
    return {builder_.constDec(raw), Own::Plain, Ty::Decimal};
}

Val ExpressionEmitter::emitName(const SyntaxNode &node) {
    auto constant = program_.valueReads.find(&node);
    if (constant != program_.valueReads.end()) {
        if (constant->second->inlined) // a literal const is its literal
            return emitExpression(*constant->second->value);
        return globals_.readGlobal(*constant->second);
    }
    const Binding &binding = *scopes_.findBinding(std::string(node.text));
    Val value = scopes_.readBinding(binding);
    if (program_.narrowedReads.count(&node) != 0)
        value = choices_.unwrapNarrowed(value, context_.concrete(binding.type));
    // A lambda may assign this variable during a later call of the same expression: the read
    // is taken now (a $variable operand would be read only at its use), and a borrowed one
    // follows rules 1 and 2 like a container element.
    if (program_.sharedReads.count(&node) != 0) {
        if (value.value->vkind == hir::ValueKind::Var && compilerMutation() != 83)
            value.value = counting_.aliasOf(value.type, value.value, "read"); // mutation 83
        value.fromContainer = value.own == Own::Borrowed;
    }
    return value;
}

// `&&`, `||`, `??` and comparisons with `null` have rules of their own.
Val ExpressionEmitter::emitBinaryForm(const SyntaxNode &node) {
    if (node.text == "&&" || node.text == "||")
        return operators_.emitLogical(node);
    if (node.text == "??" && context_.typeOf(*node.children[0]).is(TyKind::Result))
        return results_.emitResultChoice(node, false);
    if (node.text == "??")
        return choices_.emitOptionalChoice(node, false);
    if (node.children[0]->kind == NodeKind::Null || node.children[1]->kind == NodeKind::Null)
        return choices_.emitNullComparison(node);
    return operators_.emitBinary(node);
}

Val ExpressionEmitter::emitUnary(const SyntaxNode &node) {
    const SyntaxNode &operand = *node.children[0];
    Ty type = context_.typeOf(node);
    hir::Type *hirT = types_.hirType(type);
    if (node.text == "-" && type == Ty::Decimal &&
        (operand.kind == NodeKind::Integer || operand.kind == NodeKind::Double))
        return emitDecimalLiteral(operand, true);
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

// An assignment anywhere inside (a statement, so inside a block), or a `send` / `spawn`, which
// empties the locals it moves or no longer needs. A lambda's body runs later.
bool ExpressionEmitter::mayAssign(const SyntaxNode &node) const {
    if (node.kind == NodeKind::Lambda)
        return false;
    if (node.kind == NodeKind::Assignment || node.kind == NodeKind::SpawnStatement ||
        (node.kind == NodeKind::Call && program_.sendCalls.count(&node) != 0))
        return true;
    for (const SyntaxNode *child : node.children)
        if (mayAssign(*child))
            return true;
    return false;
}

bool ExpressionEmitter::mayBranch(const SyntaxNode &node) const {
    if (node.kind == NodeKind::Lambda)
        return false;
    // the forms emitted in line with a check or a loop: `channel<T>(n)` (a negative capacity
    // panics), `T.create(..)` and `E.from(n)`
    if (node.kind == NodeKind::New && isChannelTy(context_.typeOf(node)))
        return true;
    if (node.kind == NodeKind::Call && node.children[0]->kind == NodeKind::Member) {
        auto builtin = program_.builtinMembers.find(node.children[0]);
        if (builtin != program_.builtinMembers.end() &&
            (builtin->second == BuiltinMember::TypeCreate ||
             builtin->second == BuiltinMember::EnumFrom ||
             builtin->second == BuiltinMember::ValueText))
            return true;
    }
    // `__element_text` of an enum or an opt tests the value (emit/TextEmitter.cpp)
    if (node.kind == NodeKind::Call) {
        auto target = program_.callTargets.find(&node);
        if (target != program_.callTargets.end() &&
            target->second->intrinsic == Intrinsic::ElementText) {
            Ty type = context_.concrete(context_.typeOf(*node.children[1]));
            if (type.is(TyKind::Enum) || type.is(TyKind::Optional))
                return true;
        }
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

bool ExpressionEmitter::assignsTarget(const SyntaxNode &value, const SyntaxNode &target) const {
    if (value.kind == NodeKind::Lambda)
        return false;
    if (value.kind == NodeKind::Assignment) {
        const SyntaxNode &assigned = *value.children[0];
        // a field by its name, an element of any array: two names may be one object
        if (assigned.kind == target.kind &&
            (target.kind == NodeKind::Index || assigned.text == target.text))
            return true;
    }
    for (const SyntaxNode *child : value.children)
        if (assignsTarget(*child, target))
            return true;
    return false;
}

std::pair<Val, Val> ExpressionEmitter::emitAfterTarget(const std::function<Val()> &readTarget,
                                                       const SyntaxNode &value) {
    PendingValues pending(state_, counting_);
    Val old = counting_.spill(counting_.keepAsRead(readTarget()));
    if (mayLeaveEarly(value))
        pending.hold(old);
    Val result = emitExpression(value);
    return {old, result};
}

// Left-to-right evaluation. A value computed before an operand that may split the block is spilled;
// one borrowed out of a container is retained before an operand with a call (rule 2), every one
// before an operand whose block assigns. An owned one
// is listed for release before an operand that can leave.
std::vector<Val>
ExpressionEmitter::emitOperands(const std::vector<const SyntaxNode *> &nodes,
                                const std::function<Val(const std::vector<Val> &)> &readTarget) {
    std::vector<Val> values;
    PendingValues pending(state_, counting_);
    bool spilled = false;
    for (const SyntaxNode *node : nodes) {
        if (readTarget && node == nodes.back()) {
            std::vector<Val> now = values; // a boxed spill slot is read back here
            for (Val &value : now)
                if (value.value != nullptr && value.value->vkind == hir::ValueKind::Var &&
                    state_.boxed.count(static_cast<hir::Var *>(value.value)) != 0)
                    value.value = builder_.optUnwrap(types_.hirType(value.type), value.value);
            values.push_back(readTarget(now));
        }
        // A function value (a lambda or a function-typed name) has no side effect and is
        // stack-bound, so it can never be spilled into a $variable: it is made after the others.
        if (context_.typeOf(*node).is(TyKind::Function)) {
            values.push_back({});
            continue;
        }
        if (containsCall(*node))
            for (Val &earlier : values)
                earlier =
                    counting_.retainIfFromContainer(earlier, 41, 59); // mutations 41/59: rule 2
        // not a moved local: the thread takes exactly the local's own reference
        if (mayBranch(*node) && mayAssign(*node))
            for (size_t i = 0; i < values.size(); ++i) {
                auto transfer = program_.transfers.find(nodes[std::min(i, nodes.size() - 1)]);
                if (transfer == program_.transfers.end() || transfer->second != Transfer::MoveLocal)
                    values[i] = counting_.keepAsRead(values[i]);
            }
        if (mayBranch(*node)) {
            for (Val &earlier : values)
                earlier = counting_.spill(earlier);
            spilled = true;
        }
        if (mayLeaveEarly(*node))
            for (const Val &earlier : values)
                pending.hold(earlier);
        values.push_back(emitExpression(*node));
    }
    if (spilled) // a boxed spill slot is read back in the block where the operands are used
        for (Val &value : values)
            if (value.value != nullptr && value.value->vkind == hir::ValueKind::Var &&
                state_.boxed.count(static_cast<hir::Var *>(value.value)) != 0)
                value.value = builder_.optUnwrap(types_.hirType(value.type), value.value);
    for (size_t i = 0; i < nodes.size(); ++i)
        if (context_.typeOf(*nodes[i]).is(TyKind::Function))
            values[i] = emitExpression(*nodes[i]);
    return values;
}

} // namespace saqut::compiler::emit
