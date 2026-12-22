// OwnedParameterAnalysis: see OwnedParameterAnalysis.h.
#include "compiler/emit/OwnedParameterAnalysis.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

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
bool OwnedParameterAnalysis::isOwnedSuperArgument(const SyntaxNode &statement,
                                                  std::string_view name) {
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

std::vector<OwnedParameter>
OwnedParameterAnalysis::ownedConstructorParameters(const FunctionInfo *constructor, Ty classType) {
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

} // namespace saqut::compiler::emit
