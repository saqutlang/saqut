// CountedLoopShape: see CountedLoopShape.h.
#include "compiler/emit/CountedLoopShape.h"
#include "compiler/emit/ScopeEmitter.h"
#include "runtime/cycles.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr uint64_t kMaximumStep = uint64_t(1) << 20; // keeps `step * chunk` far inside i64

// True when `name` is the target of an assignment anywhere below `node` (lambda bodies included).
bool assignsName(const SyntaxNode &node, std::string_view name) {
    if (node.kind == NodeKind::Assignment && !node.children.empty() &&
        node.children[0]->kind == NodeKind::Name && node.children[0]->text == name)
        return true;
    if (node.kind == NodeKind::OutArgument && node.children[0]->text == name &&
        compilerMutation() != 1072) // mutation 1072: `out i` leaves a loop counter "unchanged"
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && assignsName(*child, name))
            return true;
    return false;
}

// True when a lambda anywhere below `node` assigns `name` (a callee could then change a bound
// unseen).
bool lambdaAssigns(const SyntaxNode &node, std::string_view name) {
    if (node.kind == NodeKind::Lambda)
        return assignsName(node, name);
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && lambdaAssigns(*child, name))
            return true;
    return false;
}

bool hasContinue(const SyntaxNode &node) {
    if (node.kind == NodeKind::Continue)
        return true;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && hasContinue(*child))
            return true;
    return false;
}

// The signed step of `i += k`, `i -= k`, `i = i + k` or `i = i - k` with a literal k; 0 otherwise.
int64_t stepOf(const SyntaxNode &step, std::string_view name) {
    if (step.kind != NodeKind::Assignment || step.children.size() != 2)
        return 0;
    const SyntaxNode &target = *step.children[0];
    const SyntaxNode *amount = step.children[1];
    if (target.kind != NodeKind::Name || target.text != name)
        return 0;
    std::string_view operation = step.text;
    if (operation == "=") {
        if (amount->kind != NodeKind::Binary || amount->children[0]->kind != NodeKind::Name ||
            amount->children[0]->text != name)
            return 0;
        operation = amount->text == "+" ? "+=" : amount->text == "-" ? "-=" : "";
        amount = amount->children[1];
    }
    if ((operation != "+=" && operation != "-=") || amount->kind != NodeKind::Integer ||
        amount->integerValue == 0 || amount->integerValue > kMaximumStep)
        return 0;
    int64_t size = static_cast<int64_t>(amount->integerValue);
    return operation == "+=" ? size : -size;
}

} // namespace

const Binding *CountedLoopShapes::localBinding(std::string_view name) {
    const Binding *binding = scopes_.findBinding(std::string(name));
    // a global or a captured local could change in any callee
    return binding == nullptr || binding->cell ? nullptr : binding;
}

// A node that calls nothing, loops nowhere and therefore polls nowhere: while it runs no other
// green thread gets in, and no array can get another length.
bool CountedLoopShapes::isPlainNode(const SyntaxNode &node) {
    auto isScalar = [&](const SyntaxNode &value) {
        Ty type = context_.typeOf(value);
        return isIntegerTy(type) || type == Ty::Double || type == Ty::Bool;
    };
    switch (node.kind) {
    case NodeKind::Integer:
    case NodeKind::Double:
    case NodeKind::Bool:
    case NodeKind::Name:
    case NodeKind::Paren:
    case NodeKind::Unary:
    case NodeKind::Index:
    case NodeKind::IfExpression:
    case NodeKind::NamedType:
    case NodeKind::ArrayType:
    case NodeKind::Block:
    case NodeKind::Let:
    case NodeKind::Const:
    case NodeKind::Declarator:
    case NodeKind::Assignment:
    case NodeKind::ExpressionStatement:
    case NodeKind::Return:
    case NodeKind::Yield:
    case NodeKind::Break:
    case NodeKind::Continue:
    case NodeKind::EmptyStatement:
    case NodeKind::IfStatement:
    case NodeKind::Missing:
        return true;
    case NodeKind::Binary: // an operator of a string is a call
        return isScalar(*node.children[0]) && isScalar(*node.children[1]);
    case NodeKind::Cast: // a conversion from or to a string is a call
        return isScalar(node) && isScalar(*node.children[0]);
    case NodeKind::Member: { // a string's `length` counts letters in a loop of std
        auto member = context_.program.builtinMembers.find(&node);
        return member == context_.program.builtinMembers.end() ||
               member->second == BuiltinMember::ArrayLength;
    }
    case NodeKind::WhileStatement:
    case NodeKind::ForStatement:
        return compilerMutation() == 732; // mutation 732: an inner loop (it polls) is let through
    case NodeKind::Call:
        return compilerMutation() == 730; // mutation 730: a call is let through
    default:
        return false;
    }
}

// Nothing below `node` can give the array `array` names another length, nor `array` another array.
bool CountedLoopShapes::cannotResize(const SyntaxNode &node, std::string_view array) {
    if (!isPlainNode(node))
        return false;
    if (node.kind == NodeKind::Assignment && node.children[0]->kind == NodeKind::Name &&
        node.children[0]->text == array && compilerMutation() != 733) // mutation 733
        return false;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr && !cannotResize(*child, array))
            return false;
    return true;
}

// The bound means the same value whenever a chunk starts, and the loop may read it there.
bool CountedLoopShapes::boundIsFixed(const SyntaxNode &bound, std::string_view variable,
                                     const SyntaxNode &body) {
    if (bound.kind == NodeKind::Integer)
        return true;
    if (bound.kind == NodeKind::Member) { // `a.length`
        auto member = context_.program.builtinMembers.find(&bound);
        const SyntaxNode &array = *bound.children[0];
        return member != context_.program.builtinMembers.end() &&
               member->second == BuiltinMember::ArrayLength && array.kind == NodeKind::Name &&
               localBinding(array.text) != nullptr && cannotResize(body, array.text);
    }
    if (bound.kind != NodeKind::Name || bound.text == variable ||
        localBinding(bound.text) == nullptr || assignsName(body, bound.text))
        return false;
    return state_.info == nullptr || state_.info->node == nullptr ||
           !lambdaAssigns(*state_.info->node, bound.text);
}

std::optional<CountedShape> CountedLoopShapes::ofFor(const SyntaxNode &node) {
    if (rt::preemptDisabled() || state_.pollSuppressed || compilerMutation() == 182)
        return std::nullopt; // mutation 182: no loop is split
    const SyntaxNode &init = *node.children[0];
    const SyntaxNode &condition = *node.children[1];
    if (init.kind != NodeKind::Let || init.children.size() != 1 ||
        init.children[0]->children.size() < 2 || condition.kind != NodeKind::Binary)
        return std::nullopt;
    const SyntaxNode &declarator = *init.children[0];
    Ty type = context_.typeOf(declarator);
    std::string_view variable = declarator.text;
    if ((type != Ty::Int && type != Ty::Long) || condition.children[0]->kind != NodeKind::Name ||
        condition.children[0]->text != variable)
        return std::nullopt;
    CountedShape shape;
    shape.bound = condition.children[1];
    shape.step = stepOf(*node.children[2], variable);
    shape.inclusive = condition.text == "<=" || condition.text == ">=";
    bool rising = condition.text == "<" || condition.text == "<=";
    bool falling = condition.text == ">" || condition.text == ">=";
    if ((rising && shape.step <= 0) || (falling && shape.step >= 0) || (!rising && !falling))
        return std::nullopt;
    const SyntaxNode &body = *node.children[3];
    if (assignsName(body, variable) || !boundIsFixed(*shape.bound, variable, body))
        return std::nullopt;
    // a debugger keeps the loops it has always seen: a body emitted twice would give a breakpoint
    // two places, and `a.length` would move the polls
    bool newShape = shape.needsRoom() || shape.bound->kind == NodeKind::Member;
    if (context_.forDebugger && newShape && compilerMutation() != 736) // mutation 736
        return std::nullopt;
    // the loop as written is emitted beside the split one: only a plain body may be emitted twice
    if (shape.needsRoom() && !cannotResize(body, {}))
        return std::nullopt;
    return shape;
}

// The step is the last statement of the body, nothing else assigns `i` and the body has no
// `continue`: the same loop as a counted `for`.
std::optional<CountedShape> CountedLoopShapes::ofWhile(const SyntaxNode &node) {
    if (rt::preemptDisabled() || state_.pollSuppressed || compilerMutation() == 182)
        return std::nullopt;
    const SyntaxNode &condition = *node.children[0];
    const SyntaxNode &body = *node.children[1];
    if (body.children.empty() || condition.kind != NodeKind::Binary || condition.text != "<" ||
        condition.children[0]->kind != NodeKind::Name)
        return std::nullopt;
    std::string_view variable = condition.children[0]->text;
    const Binding *binding = localBinding(variable);
    if (stepOf(*body.children.back(), variable) != 1 || binding == nullptr ||
        (binding->type != Ty::Int && binding->type != Ty::Long))
        return std::nullopt;
    for (size_t k = 0; k + 1 < body.children.size(); ++k)
        if (assignsName(*body.children[k], variable) || hasContinue(*body.children[k]))
            return std::nullopt;
    CountedShape shape;
    shape.bound = condition.children[1];
    if (!boundIsFixed(*shape.bound, variable, body))
        return std::nullopt;
    if (context_.forDebugger && shape.bound->kind == NodeKind::Member)
        return std::nullopt;
    return shape;
}

} // namespace saqut::compiler::emit
