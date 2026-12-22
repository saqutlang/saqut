// LambdaEmitter: see LambdaEmitter.h.
#include "compiler/emit/LambdaEmitter.h"
#include "compiler/emit/ConversionEmitter.h"
#include "compiler/emit/CountingEmitter.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/FunctionDeclarations.h"
#include "compiler/emit/ScopeEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The environment type and the HIR function of a lambda, declared on first use.
// Inside a generic copy the lambda is copied too: the shape is per lambda and type bindings.
LambdaShape &LambdaEmitter::lambdaShape(FunctionInfo &info) {
    std::vector<Ty> bound;
    for (const auto &binding : state_.bindings)
        bound.push_back(binding.second);
    InstanceKey key = instanceKey(&info, bound);
    auto found = lambdaShapes_.find(key);
    if (found != lambdaShapes_.end())
        return found->second;
    std::string base = "sqt." + info.module->symbolPrefix() + info.name + ".lambda." +
                       std::to_string(lambdaShapes_.size() + 1);
    LambdaShape &shape = lambdaShapes_[key];
    shape.environment = builder_.declareStruct(base + ".env");
    builder_.setTypeDebugKind(shape.environment, "lambda environment");
    for (const auto &capture : info.captures) {
        Ty type = context_.concrete(capture.type);
        const Binding &binding = *scopes_.findBinding(capture.name);
        shape.cells.push_back(binding.cell);
        if (binding.cell) // the variable holds the cell: capture that variable
            type = types_.syntheticStruct({{"value", slotTypeOf(type)}});
        hir::Type *field = type.is(TyKind::Function)
                               ? types_.hirType(type)
                               : builder_.stackRefType(types_.hirType(slotTypeOf(type)));
        builder_.addField(shape.environment, capture.name, field);
    }
    std::vector<hir::Type *> parameters{builder_.stackRefType(shape.environment->type)};
    std::vector<std::string> names{"env"};
    for (size_t i = 0; i < info.parameters.size(); ++i) {
        parameters.push_back(types_.hirType(info.parameters[i]));
        names.push_back(info.parameterNames[i]);
    }
    shape.function =
        builder_.declareFunction(base, types_.hirType(info.returnType), parameters, names);
    builder_.setFunctionDebugName(shape.function, "lambda");
    builder_.setFunctionDebugKind(shape.function, "lambda");
    functions_.enqueue({&info, shape.function, state_.bindings, &shape});
    return shape;
}

// A field of the current lambda's own environment: a stackref, or a bound value.
hir::Value *LambdaEmitter::captureField(int index) {
    hir::Value *environment = builder_.refLoad(state_.shape->environment->type, state_.environment);
    return builder_.fieldGet(state_.shape->environment->type, environment, index);
}

// The environment holds a reference to every captured variable; nothing is copied, so the lambda
// sees the variable as it is when it runs (DECISIONS.md L-5.6).
Val LambdaEmitter::emitLambda(const SyntaxNode &node) {
    FunctionInfo &info = *program_.lambdaInfos.at(&node);
    LambdaShape &shape = lambdaShape(info);
    std::vector<hir::FieldValue> fields;
    for (size_t i = 0; i < info.captures.size(); ++i) {
        const auto &capture = info.captures[i];
        Ty type = context_.concrete(capture.type);
        const Binding &binding = *scopes_.findBinding(capture.name);
        hir::Value *value = nullptr;
        if (binding.capture >= 0) // captured further out: pass the same reference on
            value = captureField(binding.capture);
        else if (type.is(TyKind::Function)) // a function-typed parameter: its bound value
            value = binding.value;
        else if (binding.cell)
            value = builder_.varRef(
                types_.hirType(slotTypeOf(types_.syntheticStruct({{"value", slotTypeOf(type)}}))),
                binding.value);
        else
            value = builder_.varRef(types_.hirType(slotTypeOf(type)), binding.value);
        fields.push_back({static_cast<int>(i), value});
    }
    context_.locate(node);
    hir::Value *environment = builder_.structNew(shape.environment->type, fields);
    hir::Value *function = builder_.functionReference(shape.function);
    hir::Value *bound = builder_.bind(shape.function->fnType(), function, environment);
    return {bound, Own::Plain, context_.typeOf(node)};
}

// Reading a captured name inside a lambda: through the stackref (or the bound value itself).
Val LambdaEmitter::readCapture(const Binding &binding) {
    hir::Value *field = captureField(binding.capture);
    if (binding.type.is(TyKind::Function))
        return {field, Own::Plain, binding.type};
    Ty slot = slotTypeOf(binding.type);
    hir::Value *value = builder_.refLoad(types_.hirType(slot), field);
    if (isBoxed(binding.type))
        value = builder_.optUnwrap(types_.hirType(binding.type), value);
    return {value, isReferenceTy(binding.type) ? Own::Borrowed : Own::Plain, binding.type};
}

// Assigning a captured variable: the local rules 6 and 11 through the reference (take the new
// value, read the old one, write, release the old one).
void LambdaEmitter::storeIntoCapture(const Binding &binding, Val value) {
    Ty slot = slotTypeOf(binding.type);
    hir::Type *slotT = types_.hirType(slot);
    hir::Value *reference = captureField(binding.capture);
    hir::Value *stored = value.value;
    if (isBoxed(binding.type))
        stored = builder_.optSome(types_.hirType(binding.type), value.value);
    if (!isReferenceTy(binding.type)) {
        builder_.refStore(slotT, reference, stored);
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 81) // mutation 81: rule 6
        counting_.retainValue(value);
    hir::Value *old = builder_.refLoad(slotT, reference);
    builder_.refStore(slotT, reference, stored);
    if (compilerMutation() != 82) // mutation 82: rule 11, the old value leaks
        counting_.releaseValue({old, Own::Owned, slot});
}

// `check(v)`: a call of a function-typed parameter (or of a captured one) through call_bound.
Val LambdaEmitter::emitLocalCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    Ty type = context_.typeOf(callee);
    std::vector<const SyntaxNode *> argumentNodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = expressions_.emitOperands(argumentNodes);
    std::vector<Ty> parameters = type.parameters();
    for (size_t i = 0; i < arguments.size(); ++i) {
        arguments[i] = counting_.retainIfFromContainer(arguments[i], 40, 58); // rule 1
        arguments[i] = conversions_.convertTo(arguments[i], parameters[i]);
    }
    Val bound = scopes_.readBinding(
        *scopes_.findBinding(std::string(callee.text))); // no side effect: read last
    context_.locate(node);
    std::vector<hir::Value *> values;
    for (const Val &argument : arguments)
        values.push_back(argument.value);
    Ty returnType = type.element();
    hir::Instruction *call = builder_.callBound(types_.hirType(returnType), bound.value, values);
    if (compilerMutation() != 8)
        for (const Val &argument : arguments)
            counting_.releaseIfOwned(argument);
    return {call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
}

} // namespace saqut::compiler::emit
