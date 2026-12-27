// See NullFacts.h. Only a bare local name narrows: no field, element or module value.
#include "compiler/check/NullFacts.h"
#include "compiler/check/LocalScopes.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

const SyntaxNode &withoutParentheses(const SyntaxNode &node) {
    const SyntaxNode *inner = &node;
    while (inner->kind == NodeKind::Paren)
        inner = inner->children[0];
    return *inner;
}

void collect(const SyntaxNode &node, bool inLambda, AssignedNames &names) {
    bool writes = node.kind == NodeKind::Assignment || node.kind == NodeKind::OutArgument;
    if (writes && !node.children.empty() && node.children[0]->kind == NodeKind::Name) {
        names.anywhere.insert(node.children[0]->text);
        bool compound = node.kind == NodeKind::Assignment && node.text != "=";
        if (!compound || compilerMutation() == 1450) // mutation 1450: `+=` forgets the fact
            names.emptying.insert(node.children[0]->text);
        if (inLambda)
            names.inLambda.insert(node.children[0]->text);
    }
    bool lambda = inLambda || node.kind == NodeKind::Lambda;
    for (const SyntaxNode *child : node.children)
        if (child != nullptr)
            collect(*child, lambda, names);
}

std::vector<Symbol *> both(const std::vector<Symbol *> &a, const std::vector<Symbol *> &b) {
    std::vector<Symbol *> result = a;
    result.insert(result.end(), b.begin(), b.end());
    return result;
}

std::vector<Symbol *> common(const std::vector<Symbol *> &a, const std::vector<Symbol *> &b) {
    std::vector<Symbol *> result;
    for (Symbol *symbol : a)
        if (std::find(b.begin(), b.end(), symbol) != b.end())
            result.push_back(symbol);
    return result;
}

} // namespace

AssignedNames assignedNames(const SyntaxNode &node) {
    AssignedNames names;
    collect(node, false, names);
    return names;
}

void FlowState::meet(const FlowState &other) {
    for (size_t i = 0; i < assigned.size() && i < other.assigned.size(); ++i)
        assigned[i] = assigned[i] && other.assigned[i];
    for (size_t i = 0; i < narrowed.size() && i < other.narrowed.size(); ++i)
        narrowed[i] = narrowed[i] && other.narrowed[i];
}

const AssignedNames &LocalScopes::assignedIn(const SyntaxNode &node) const {
    auto found = assignedCache_.find(&node);
    if (found == assignedCache_.end())
        found = assignedCache_.emplace(&node, assignedNames(node)).first;
    return found->second;
}

// Every new opt local: whether it can narrow at all depends on who assigns it.
void LocalScopes::trackOptional(Symbol &symbol, const std::string &name) {
    if (!symbol.type.is(TyKind::Optional))
        return;
    const FunctionInfo *function = body_.function.current;
    if (function == nullptr || function->node == nullptr) {
        symbol.reassigned = true; // unknown: the strict answer
    } else {
        const AssignedNames &names = assignedIn(*function->node);
        symbol.reassigned = names.anywhere.count(name) != 0;
        symbol.narrowable =
            names.inLambda.count(name) == 0 || compilerMutation() == 1446; // mutation 1446
    }
    body_.optionalLocals.push_back(&symbol);
}

NullFacts LocalScopes::factsOf(const SyntaxNode &written) const {
    const SyntaxNode &condition = withoutParentheses(written);
    NullFacts facts;
    if (condition.kind == NodeKind::Unary && condition.text == "!") {
        NullFacts inner = factsOf(*condition.children[0]);
        return {inner.whenFalse, inner.whenTrue};
    }
    if (condition.kind != NodeKind::Binary)
        return facts;
    if (condition.text == "&&" || condition.text == "||") {
        NullFacts left = factsOf(*condition.children[0]);
        NullFacts right = factsOf(*condition.children[1]);
        if (condition.text == "&&")
            facts = {both(left.whenTrue, right.whenTrue), common(left.whenFalse, right.whenFalse)};
        else if (compilerMutation() == 1440) // mutation 1440: `||` is read like `&&`
            facts = {both(left.whenTrue, right.whenTrue), both(left.whenFalse, right.whenFalse)};
        else
            facts = {common(left.whenTrue, right.whenTrue), both(left.whenFalse, right.whenFalse)};
    } else if (condition.text == "==" || condition.text == "!=") {
        bool nullOnLeft = condition.children[0]->kind == NodeKind::Null;
        if (!nullOnLeft && condition.children[1]->kind != NodeKind::Null)
            return facts;
        const SyntaxNode &value = withoutParentheses(*condition.children[nullOnLeft ? 1 : 0]);
        if (value.kind != NodeKind::Name)
            return facts;
        Symbol *symbol = lookupLocal(std::string(value.text));
        if (symbol == nullptr || !symbol->type.is(TyKind::Optional))
            return facts;
        (condition.text == "!=" ? facts.whenTrue : facts.whenFalse).push_back(symbol);
        return facts;
    }
    // a value block inside the condition may assign what another part of it tested
    const AssignedNames &written_ = assignedIn(condition);
    auto drop = [&](std::vector<Symbol *> &list) {
        std::erase_if(list, [&](const Symbol *symbol) {
            for (const auto &scope : body_.scopes)
                for (const auto &[name, candidate] : scope)
                    if (&candidate == symbol)
                        return written_.anywhere.count(name) != 0;
            return false;
        });
    };
    drop(facts.whenTrue);
    drop(facts.whenFalse);
    return facts;
}

void LocalScopes::applyFacts(const std::vector<Symbol *> &facts) {
    for (Symbol *symbol : facts)
        if (symbol->narrowable)
            symbol->narrowed = true;
}

void LocalScopes::restoreFacts(const FlowState &state) {
    for (size_t i = 0; i < state.narrowed.size() && i < body_.optionalLocals.size(); ++i)
        body_.optionalLocals[i]->narrowed = state.narrowed[i];
}

void LocalScopes::meetFacts(const FlowState &state) {
    for (size_t i = 0; i < state.narrowed.size() && i < body_.optionalLocals.size(); ++i)
        body_.optionalLocals[i]->narrowed = body_.optionalLocals[i]->narrowed && state.narrowed[i];
}

// What a loop or a skipped value block assigns is not known afterwards.
void LocalScopes::forgetAssigned(const SyntaxNode &node) {
    if (compilerMutation() == 1442) // mutation 1442: the facts before a loop survive it
        return;
    for (std::string_view name : assignedIn(node).emptying)
        forgetAssigned(std::string(name));
}

void LocalScopes::forgetAssigned(const std::string &name) {
    for (const auto &scope : body_.scopes) {
        auto found = scope.find(name);
        if (found != scope.end())
            const_cast<Symbol &>(found->second).narrowed = false;
    }
}

// A lambda or `defer` body runs later: a fact goes in only when the local is never assigned again.
// A callback runs while the function goes on, so such a local does not narrow inside it at all.
void LocalScopes::enterDeferredBody(bool callback, std::vector<Symbol *> &blocked) {
    for (Symbol *symbol : body_.optionalLocals) {
        if (!symbol->reassigned || compilerMutation() == 1445) // mutation 1445
            continue;
        symbol->narrowed = false;
        if (callback && symbol->narrowable) {
            symbol->narrowable = false;
            blocked.push_back(symbol);
        }
    }
}

void LocalScopes::leaveDeferredBody(const std::vector<Symbol *> &blocked) {
    for (Symbol *symbol : blocked)
        symbol->narrowable = true;
}

} // namespace saqut::compiler
