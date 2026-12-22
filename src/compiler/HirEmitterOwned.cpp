// HIR generation: owned constructor parameters (DECISIONS.md K-111, docs/heavyir-ownership.md
// part d). A constructor parameter of a reference type that the body stores whole into one field
// (`this.f = p`) or hands to `super(...)` is `owned`: the caller passes a +1 and the init function
// moves it. This file decides which parameters qualify; the emitter acts on the verdict (the
// callee in bindParameter / emitConstructorReturn, the caller in initArguments).
#include "support/CompilerMutation.h"
#include "compiler/HirEmitter.h"

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

bool containsKind(const SyntaxNode &node, NodeKind kind) {
    if (node.kind == kind)
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && containsKind(*child, kind))
            return true;
    return false;
}

unsigned countNames(const SyntaxNode &node, std::string_view name) {
    unsigned count = node.kind == NodeKind::Name && node.text == name ? 1 : 0;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            count += countNames(*child, name);
    return count;
}

// A class instance, string, array, or an optional of those. Value structs, results and weak
// boxes are not moved this way (they stay borrowed: fewer things change).
bool isOwnableType(Ty type) {
    switch (type.kind()) {
    case TyKind::String:
    case TyKind::Array:
        return true;
    case TyKind::Struct:
        return type.structInfo()->classInfo != nullptr;
    case TyKind::Optional:
        return isOwnableType(type.element());
    default:
        return false;
    }
}

// `this.field = name` (plain assignment of the whole parameter)
bool isWholeFieldStore(const SyntaxNode &node, std::string_view name) {
    return node.kind == NodeKind::Assignment && node.text == "=" &&
           node.children[0]->kind == NodeKind::Member &&
           node.children[0]->children[0]->kind == NodeKind::This &&
           node.children[1]->kind == NodeKind::Name && node.children[1]->text == name;
}

bool containsWholeFieldStore(const SyntaxNode &node, std::string_view name) {
    if (isWholeFieldStore(node, name))
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && containsWholeFieldStore(*child, name))
            return true;
    return false;
}

} // namespace

// Is argument `index` of this `super(...)` call a whole use of `name` at an owned position of the
// base constructor?
bool HirEmitter::isOwnedSuperArgument(const SyntaxNode &statement, std::string_view name) {
    if (statement.kind != NodeKind::ExpressionStatement)
        return false;
    const SyntaxNode &call = *statement.children[0];
    if (call.kind != NodeKind::Call || call.children[0]->kind != NodeKind::Super)
        return false;
    auto base = program_.constructorCalls.find(&call);
    if (base == program_.constructorCalls.end())
        return false;
    Ty baseType = Ty::structOf(base->second);
    std::vector<OwnedParameter> owned =
        ownedConstructorParameters(base->second->classInfo->constructor, baseType);
    for (size_t i = 1; i < call.children.size(); ++i)
        if (call.children[i]->kind == NodeKind::Name && call.children[i]->text == name)
            return i - 1 < owned.size() && owned[i - 1].owned;
    return false;
}

std::vector<HirEmitter::OwnedParameter>
HirEmitter::ownedConstructorParameters(const FunctionInfo *constructor, Ty classType) {
    std::vector<OwnedParameter> result;
    if (constructor == nullptr || constructor->node == nullptr)
        return result;
    result.assign(constructor->parameters.size(), {});
    const SyntaxNode &body = *constructor->node->children[2];
    bool hasReturn = containsKind(body, NodeKind::Return);
    TypeBindings bindings = bindingsOf(classType);
    for (size_t i = 0; i < result.size(); ++i) {
        const std::string &name = constructor->parameterNames[i];
        if (!isOwnableType(substitute(constructor->parameters[i], bindings)) ||
            constructor->assignedParameters[i] || constructor->capturedParameters[i] ||
            countNames(body, name) != 1)
            continue;
        const SyntaxNode *statement = nullptr; // the top-level statement that holds the one mention
        for (const SyntaxNode *candidate : body.children)
            if (countNames(*candidate, name) == 1)
                statement = candidate;
        if (statement != nullptr &&
            (isWholeFieldStore(*statement, name) || isOwnedSuperArgument(*statement, name))) {
            result[i] = {true, !hasReturn}; // a straight line: the move is certain, no copy needed
        } else if (statement != nullptr && containsWholeFieldStore(*statement, name)) {
            result[i] = {true,
                         false}; // a conditional or nested store: a local copy keeps the count
        }
    }
    return result;
}

// The callee side. A directly moved parameter is read once by its one use (readBinding hands out
// the +1); otherwise the parameter moves into a local at entry, which the scope releases like any
// owned local (the store of `this.f = p` then retains, as for every borrowed read).
void HirEmitter::bindOwnedParameter(const FunctionInfo &info, size_t index, hir::Param *parameter) {
    Ty type = concrete(info.parameters[index]);
    const std::string &name = info.parameterNames[index];
    if (index < state_.constructorOwned.size() && state_.constructorOwned[index].direct) {
        state_.movableParameters[parameter] = {type, false};
        state_.scopes.back().names[name] = {parameter, type};
        return;
    }
    hir::Var *copy = declareLocal(type, name);
    builder_.setVariableDebugName(copy, name);
    storeIntoVariable(copy, {parameter, Own::Owned, type}, true);
    state_.scopes.back().names[name] = {copy, type};
    if (compilerMutation() != 167) // mutation 167: the owned parameter is never released (leak)
        keepReference(copy, type, substitute(info.parameters[index], state_.bindings));
}

// A directly moved parameter whose use never ran (the checker's name resolution found another
// binding there, or the constructor ends first) still owns its +1: release it.
void HirEmitter::releaseUnmovedParameters() {
    for (auto &entry : state_.movableParameters)
        if (!entry.second.moved && compilerMutation() != 167)
            releaseValue({entry.first, Own::Owned, entry.second.type});
}

// After the init call: an argument at a borrowed position is released like any call argument; one
// at an owned position was handed over (K-111). Mutation 166 releases it anyway (a double release).
void HirEmitter::releaseArgumentsAfterInit(const hir::Function *init,
                                           const std::vector<Val> &arguments) {
    for (size_t i = 0; i < arguments.size(); ++i)
        if (!init->params[i]->owned || compilerMutation() == 166)
            releaseIfOwned(arguments[i]);
}

} // namespace saqut::compiler
