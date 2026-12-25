// MemberEmitter: see MemberEmitter.h.
#include "compiler/emit/MemberEmitter.h"
#include "compiler/CastRules.h"
#include "compiler/emit/ArrayEmitter.h"
#include "compiler/emit/CallEmitter.h"
#include "compiler/emit/CallbackEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ErrorEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FlowEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/HandleEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/emit/ResultEmitter.h"
#include "compiler/emit/SwitchEmitter.h"
#include "compiler/emit/TextEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val MemberEmitter::emitMember(const SyntaxNode &node) {
    BuiltinMember member = program_.builtinMembers.at(&node);
    if (member == BuiltinMember::EnumValue)
        return switches_.emitEnumValue(node);
    Ty type = context_.typeOf(node);
    if (member == BuiltinMember::TypeMaximum || member == BuiltinMember::TypeMinimum) {
        __int128 bound =
            member == BuiltinMember::TypeMaximum ? integerMaximum(type) : integerMinimum(type);
        hir::Type *hirT = types_.hirType(type);
        if (isSignedIntegerTy(type))
            return {builder_.constSigned(hirT, static_cast<int64_t>(bound)), Own::Plain, type};
        return {builder_.constInt(hirT, static_cast<uint64_t>(bound)), Own::Plain, type};
    }
    Val base = expressions_.emitExpression(*node.children[0]);
    context_.locate(node);
    if (member == BuiltinMember::ChannelLength || member == BuiltinMember::ChannelCapacity)
        return handles_.emitChannelMember(member, base);
    if (member == BuiltinMember::ErrorStack) {
        hir::Value *text = errors_.stackText(base.value);
        counting_.releaseIfOwned(base);
        return {text, Own::Owned, Ty::String};
    }
    hir::Value *length = nullptr;
    Ty baseType = context_.typeOf(*node.children[0]);
    if (member == BuiltinMember::ArrayLength)
        length = builder_.arrayLen(types_.hirType(baseType.element()), base.value);
    else if (member == BuiltinMember::StringByteLength)
        length = builder_.stringLen(base.value);
    else // StringLength: Unicode code points (DECISIONS.md L-10.4), counted by std `letterCount`
        length = builder_.call(functions_.standardFunction("letterCount"), {base.value});
    Val result{member == BuiltinMember::StringLength ? length : flow_.toInt(length), Own::Plain,
               Ty::Int};
    counting_.releaseIfOwned(base);
    return result;
}

Val MemberEmitter::emitMethodCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    if (program_.callbacks.count(&node) != 0) { // `onMessage` is not a call of the method
        callbacks_.emitCallback(node);
        return {nullptr, Own::Plain, Ty::Void};
    }
    if (program_.methodCalls.count(&callee) != 0)
        return objects_.emitClassMethodCall(node);
    BuiltinMember member = program_.builtinMembers.at(&callee);
    if (member == BuiltinMember::WeakGet)
        return results_.emitWeakGet(node);
    if (member == BuiltinMember::TypeCreate)
        return arrays_.emitTypeCreate(node);
    if (member == BuiltinMember::EnumFrom)
        return switches_.emitEnumFrom(node);
    if (member == BuiltinMember::ValueText) { // `color.toString()`, `maybe.toString()`
        Val receiver = expressions_.emitExpression(*callee.children[0]);
        context_.locate(node);
        receiver = counting_.retainIfFromContainer(receiver, 40, 58);
        receiver = counting_.spill(receiver); // released after the blocks of the text
        Val text = texts_.emitText(node, receiver, false);
        counting_.releaseIfOwned(receiver);
        return text;
    }
    if (member == BuiltinMember::StandardFunction) { // `s.trim()`: the receiver goes first
        std::vector<const SyntaxNode *> argumentNodes;
        if (!program_.callTargets.at(&node)->typeMember) // `int.parse(s)`: the type is no value
            argumentNodes.push_back(callee.children[0]);
        argumentNodes.insert(argumentNodes.end(), node.children.begin() + 1, node.children.end());
        return calls_.emitCallTo(node, *program_.callTargets.at(&node), argumentNodes);
    }
    // ArrayPush: `a.push(v)` moves v into the array (rule 6: a borrowed v is retained first).
    std::vector<Val> operands = expressions_.emitOperands({callee.children[0], node.children[1]});
    context_.locate(node);
    const Val &array = operands[0];
    Ty element = context_.typeOf(*callee.children[0]).element();
    Val value = conversions_.convertTo(operands[1], element);
    if (value.own == Own::Borrowed && compilerMutation() != 43) // mutation 43: push borrows
        counting_.retainValue(value);
    if (state_.lockDepth > 0 && isReferenceTy(element))
        value = lockGuard_.enterProtected(array, {value.value, Own::Owned, element});
    builder_.arrayPush(types_.hirType(element), array.value, value.value);
    counting_.releaseIfOwned(array);
    return {nullptr, Own::Plain, Ty::Void};
}

} // namespace saqut::compiler::emit
