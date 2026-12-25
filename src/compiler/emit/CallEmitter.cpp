// CallEmitter: see CallEmitter.h.
#include "compiler/emit/CallEmitter.h"
#include "compiler/emit/ArrayEmitter.h"
#include "compiler/emit/CallSiteEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/ExternEmitter.h"
#include "compiler/emit/ForeignEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/IntrinsicEmitter.h"
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/LocalEmitter.h"
#include "compiler/emit/LockGuardEmitter.h"
#include "compiler/emit/ObjectEmitter.h"
#include "compiler/emit/ResultEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// `name.load()` of an `extern optional` block.
Val CallEmitter::emitForeignLoad(const SyntaxNode &node) {
    context_.locate(node);
    return foreign_.emitLoad(node);
}

// `handle.close()` of an `extern` handle.
Val CallEmitter::emitForeignClose(const SyntaxNode &node) {
    Val handle = expressions_.emitExpression(*node.children[0]->children[0]);
    context_.locate(node);
    foreign_.emitClose(node, handle);
    counting_.releaseIfOwned(handle);
    return {nullptr, Own::Plain, Ty::Void};
}

Val CallEmitter::emitCall(const SyntaxNode &node) {
    if (program_.errorCalls.count(&node) != 0)
        return results_.emitErrorCall(node);
    if (program_.weakCalls.count(&node) != 0)
        return results_.emitWeakCall(node);
    if (node.children[0]->kind == NodeKind::Super)
        return objects_.emitSuperCall(node);
    auto found = program_.callTargets.find(&node);
    if (found == program_.callTargets.end()) // a function-typed parameter (DECISIONS.md L-5.3)
        return lambdas_.emitLocalCall(node);
    std::vector<const SyntaxNode *> argumentNodes(node.children.begin() + 1, node.children.end());
    return emitCallTo(node, *found->second, argumentNodes);
}

// The call of `target` with the arguments written as `argumentNodes`: a call by name passes the
// call's own arguments; a std member call (`s.trim()`) passes the receiver first.
Val CallEmitter::emitCallTo(const SyntaxNode &node, FunctionInfo &targetInfo,
                            const std::vector<const SyntaxNode *> &argumentNodes) {
    FunctionInfo *target = &targetInfo;
    if (target->intrinsic != Intrinsic::None)
        return intrinsics_.emitIntrinsic(node, *target, argumentNodes);
    TypeBindings callBindings = functions_.callBindings(node, *target);
    std::vector<Val> arguments = emitArguments(*target, argumentNodes, callBindings);
    context_.locate(node);
    Val result{nullptr, Own::Plain, target->returnType};
    if (target->external)
        result = foreign_.emitCall(node, *target, argumentNodes, arguments);
    else if (target->builtin)
        callBuiltin(*target, arguments);
    else if (target->primitive)
        result = callPrimitive(*target, arguments);
    else
        result = callFunction(node, *target, callBindings, arguments);
    if (compilerMutation() != 8) // mutation 8: owned argument temporaries leak
        for (const Val &argument : arguments)
            counting_.releaseIfOwned(argument);
    return result;
}

// The operands of a call, in the form the callee takes them.
std::vector<Val> CallEmitter::emitArguments(FunctionInfo &callee,
                                            const std::vector<const SyntaxNode *> &argumentNodes,
                                            const TypeBindings &callBindings) {
    FunctionInfo *target = &callee;
    std::vector<Val> arguments = expressions_.emitOperands(argumentNodes);
    if (target->typeMember) // K-89: the first parameter names the type, its value is never read
        arguments.insert(arguments.begin(), Val{types_.zeroValue(target->parameters[0]), Own::Plain,
                                                target->parameters[0]});
    if (target->variadic)
        packVariadic(*target, argumentNodes, arguments);
    for (size_t i = 0; i < arguments.size(); ++i) {
        // rule 1: a container element lives through the call
        arguments[i] =
            counting_.retainIfFromContainer(arguments[i], 40, 58); // mutations 40/58: rule 1
        arguments[i] =
            conversions_.convertTo(arguments[i], substitute(target->parameters[i], callBindings));
    }
    // a method of an array that may be protected can store what it is given (`insert`, `fill`)
    if (state_.lockDepth > 0 && !arguments.empty() &&
        context_.concrete(arguments[0].type).is(TyKind::Array))
        for (size_t i = 1; i < arguments.size(); ++i)
            arguments[i] = lockGuard_.enterProtected(arguments[0], arguments[i]);
    return arguments;
}

void CallEmitter::callBuiltin(FunctionInfo &callee, const std::vector<Val> &arguments) {
    FunctionInfo *target = &callee;
    // TEMPORARY binding (#320 moves it to the native-function registry): print(int) widens to
    // i64.
    hir::Value *argument = arguments[0].value;
    hir::Type *parameter = types_.hirType(target->parameters[0]);
    if (target->parameters[0] == Ty::Int) {
        parameter = types_.hirType(Ty::Long);
        if (compilerMutation() != 26) // mutation 26: no widening (the verifier must reject it)
            argument = builder_.conv(types_.hirType(Ty::Int), argument, parameter);
    }
    builder_.call(externs_.externFunction(target->externName, parameter), {argument});
}

Val CallEmitter::callPrimitive(FunctionInfo &callee, const std::vector<Val> &arguments) {
    FunctionInfo *target = &callee;
    std::vector<hir::Type *> parameterTypes;
    std::vector<hir::Value *> values;
    for (size_t i = 0; i < arguments.size(); ++i) {
        Ty parameter = target->parameters[i];
        hir::Value *value = arguments[i].value;
        // C++ may read a whole 32-bit register: `bool` and `byte` arguments are widened
        if (target->foreign && (parameter == Ty::Bool || parameter == Ty::Byte)) {
            value = builder_.conv(types_.hirType(parameter), value, types_.hirType(Ty::Int));
            parameter = Ty::Int;
        }
        parameterTypes.push_back(types_.hirType(parameter));
        values.push_back(value);
    }
    hir::Instruction *call =
        hir::runtimeSignature(target->externName) != nullptr
            ? builder_.callRuntime(types_.hirType(target->returnType), target->externName, values)
            : builder_.call(externs_.externFunction(target->externName,
                                                    types_.hirType(target->returnType),
                                                    parameterTypes),
                            values);
    return {call, isReferenceTy(target->returnType) ? Own::Owned : Own::Plain, target->returnType};
}

Val CallEmitter::callFunction(const SyntaxNode &node, FunctionInfo &callee_,
                              const TypeBindings &callBindings, const std::vector<Val> &arguments) {
    FunctionInfo *target = &callee_;
    std::vector<hir::Value *> values;
    for (const Val &argument : arguments)
        values.push_back(argument.value);
    hir::Function *callee = functions_.isDeclared(target) ? functions_.functionOf(target) : nullptr;
    if (!callBindings.empty()) {
        std::vector<Ty> types;
        for (const auto &binding : callBindings)
            types.push_back(binding.second);
        callee = functions_.functionInstance(*target, types);
    }
    Ty returnType = substitute(target->returnType, callBindings);
    if (callSites_.needsSite(*target)) // the std function reports its panics at this call
        for (hir::Value *site : callSites_.siteArguments(node))
            values.push_back(site);
    // a temporary the callee borrows is listed for the length of the call
    std::vector<int> held;
    for (size_t i = 0; i < arguments.size(); ++i)
        if (arguments[i].own == Own::Owned && !callee->params[i]->owned &&
            locals_.outlivesSweep(substitute(target->parameters[i], callBindings)))
            held.push_back(roots_.hold(arguments[i].value));
    hir::Instruction *call = builder_.call(callee, values);
    Val result{call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
    for (int slot : held)
        roots_.drop(slot);
    return result;
}

// DECISIONS.md L-4.7: the arguments after the fixed ones become one new array (owned, released
// after the call like any owned argument); `...array` passes that array itself.
void CallEmitter::packVariadic(const FunctionInfo &target,
                               const std::vector<const SyntaxNode *> &argumentNodes,
                               std::vector<Val> &arguments) {
    size_t fixed = target.parameters.size() - 1;
    bool spread =
        argumentNodes.size() == fixed + 1 && argumentNodes[fixed]->kind == NodeKind::SpreadArgument;
    if (spread)
        return;
    std::vector<Val> extra(arguments.begin() + static_cast<long>(fixed), arguments.end());
    arguments.resize(fixed);
    Val packed = arrays_.arrayOf(extra, target.parameters.back());
    if (compilerMutation() == 76) // mutation 76: the packed array is never released (leak)
        packed.own = Own::Borrowed;
    arguments.push_back(packed);
}

} // namespace saqut::compiler::emit
