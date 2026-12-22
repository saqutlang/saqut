// HIR generation: lambdas (DECISIONS.md L-5, 5.8). A lambda is a separate HIR function whose
// first parameter is a stackref to its environment: a struct with one field per captured outer
// name. A captured variable is a stackref to the caller's $variable (the body reads and writes it
// in place); a captured function value is the bound value itself. At the call site the
// environment is built and `bind` makes the bound value (docs/heavyir-lowering.md "Stack
// references"). Nothing here allocates or counts: the stack-bound values cannot escape (verifier).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::SyntaxNode;

// The environment type and the HIR function of a lambda, declared on first use.
// Inside a generic copy the lambda is copied too: the shape is per lambda and type bindings.
HirEmitter::LambdaShape &HirEmitter::lambdaShape(FunctionInfo &info) {
    std::vector<Ty> bound;
    for (const auto &binding : state_.bindings)
        bound.push_back(binding.second);
    InstanceKey key = emit::instanceKey(&info, bound);
    auto found = lambdaShapes_.find(key);
    if (found != lambdaShapes_.end())
        return found->second;
    std::string base = "sqt." + info.module->symbolPrefix() + info.name + ".lambda." +
                       std::to_string(lambdaShapes_.size() + 1);
    LambdaShape &shape = lambdaShapes_[key];
    shape.environment = builder_.declareStruct(base + ".env");
    builder_.setTypeDebugKind(shape.environment, "lambda environment");
    for (const auto &capture : info.captures) {
        Ty type = concrete(capture.type);
        const Binding &binding = *findBinding(capture.name);
        shape.cells.push_back(binding.cell);
        if (binding.cell) // the variable holds the cell: capture that variable
            type = syntheticStruct({{"value", slotTypeOf(type)}});
        hir::Type *field = type.is(TyKind::Function)
                               ? hirType(type)
                               : builder_.stackRefType(hirType(slotTypeOf(type)));
        builder_.addField(shape.environment, capture.name, field);
    }
    std::vector<hir::Type *> parameters{builder_.stackRefType(shape.environment->type)};
    std::vector<std::string> names{"env"};
    for (size_t i = 0; i < info.parameters.size(); ++i) {
        parameters.push_back(hirType(info.parameters[i]));
        names.push_back(info.parameterNames[i]);
    }
    shape.function = builder_.declareFunction(base, hirType(info.returnType), parameters, names);
    builder_.setFunctionDebugName(shape.function, "lambda");
    builder_.setFunctionDebugKind(shape.function, "lambda");
    pending_.push_back({&info, shape.function, state_.bindings, &shape});
    return shape;
}

// A field of the current lambda's own environment: a stackref, or a bound value.
hir::Value *HirEmitter::captureField(int index) {
    hir::Value *environment = builder_.refLoad(state_.shape->environment->type, state_.environment);
    return builder_.fieldGet(state_.shape->environment->type, environment, index);
}

// The environment holds a reference to every captured variable; nothing is copied, so the lambda
// sees the variable as it is when it runs (DECISIONS.md L-5.6).
HirEmitter::Val HirEmitter::emitLambda(const SyntaxNode &node) {
    FunctionInfo &info = *program_.lambdaInfos.at(&node);
    LambdaShape &shape = lambdaShape(info);
    std::vector<hir::FieldValue> fields;
    for (size_t i = 0; i < info.captures.size(); ++i) {
        const auto &capture = info.captures[i];
        Ty type = concrete(capture.type);
        const Binding &binding = *findBinding(capture.name);
        hir::Value *value = nullptr;
        if (binding.capture >= 0) // captured further out: pass the same reference on
            value = captureField(binding.capture);
        else if (type.is(TyKind::Function)) // a function-typed parameter: its bound value
            value = binding.value;
        else if (binding.cell)
            value = builder_.varRef(
                hirType(slotTypeOf(syntheticStruct({{"value", slotTypeOf(type)}}))), binding.value);
        else
            value = builder_.varRef(hirType(slotTypeOf(type)), binding.value);
        fields.push_back({static_cast<int>(i), value});
    }
    locate(node);
    hir::Value *environment = builder_.structNew(shape.environment->type, fields);
    hir::Value *function = builder_.functionReference(shape.function);
    hir::Value *bound = builder_.bind(shape.function->fnType(), function, environment);
    return {bound, Own::Plain, typeOf(node)};
}

// Reading a captured name inside a lambda: through the stackref (or the bound value itself).
HirEmitter::Val HirEmitter::readCapture(const Binding &binding) {
    hir::Value *field = captureField(binding.capture);
    if (binding.type.is(TyKind::Function))
        return {field, Own::Plain, binding.type};
    Ty slot = slotTypeOf(binding.type);
    hir::Value *value = builder_.refLoad(hirType(slot), field);
    if (isBoxed(binding.type))
        value = builder_.optUnwrap(hirType(binding.type), value);
    return {value, isReferenceTy(binding.type) ? Own::Borrowed : Own::Plain, binding.type};
}

// Assigning a captured variable: the local rules 6 and 11 through the reference (take the new
// value, read the old one, write, release the old one).
void HirEmitter::storeIntoCapture(const Binding &binding, Val value) {
    Ty slot = slotTypeOf(binding.type);
    hir::Type *slotT = hirType(slot);
    hir::Value *reference = captureField(binding.capture);
    hir::Value *stored = value.value;
    if (isBoxed(binding.type))
        stored = builder_.optSome(hirType(binding.type), value.value);
    if (!isReferenceTy(binding.type)) {
        builder_.refStore(slotT, reference, stored);
        return;
    }
    if (value.own == Own::Borrowed && compilerMutation() != 81) // mutation 81: rule 6
        retainValue(value);
    hir::Value *old = builder_.refLoad(slotT, reference);
    builder_.refStore(slotT, reference, stored);
    if (compilerMutation() != 82) // mutation 82: rule 11, the old value leaks
        releaseValue({old, Own::Owned, slot});
}

// `check(v)`: a call of a function-typed parameter (or of a captured one) through call_bound.
HirEmitter::Val HirEmitter::emitLocalCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    Ty type = typeOf(callee);
    std::vector<const SyntaxNode *> argumentNodes(node.children.begin() + 1, node.children.end());
    std::vector<Val> arguments = emitOperands(argumentNodes);
    std::vector<Ty> parameters = type.parameters();
    for (size_t i = 0; i < arguments.size(); ++i) {
        arguments[i] = retainIfFromContainer(arguments[i], 40, 58); // rule 1
        arguments[i] = convertTo(arguments[i], parameters[i]);
    }
    Val bound = readBinding(*findBinding(std::string(callee.text))); // no side effect: read last
    locate(node);
    std::vector<hir::Value *> values;
    for (const Val &argument : arguments)
        values.push_back(argument.value);
    Ty returnType = type.element();
    hir::Instruction *call = builder_.callBound(hirType(returnType), bound.value, values);
    if (compilerMutation() != 8)
        for (const Val &argument : arguments)
            releaseIfOwned(argument);
    return {call, isReferenceTy(returnType) ? Own::Owned : Own::Plain, returnType};
}

} // namespace saqut::compiler
