// See LocalScopes.h. A lambda is checked in place, with the outer scopes visible: every outer
// name it uses becomes a capture of it and of every lambda between it and the name's scope
// (DECISIONS.md L-5.6, 5.8).
#include "compiler/check/LocalScopes.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void LocalScopes::popScope() {
    const auto &scope = body_.scopes.back();
    auto drop = [&](std::vector<Symbol *> &list) {
        std::vector<Symbol *> kept;
        for (Symbol *symbol : list) {
            bool inScope = false;
            for (const auto &entry : scope)
                if (&entry.second == symbol)
                    inScope = true;
            if (!inScope)
                kept.push_back(symbol);
        }
        list = std::move(kept);
    };
    drop(body_.lateLocals);
    drop(body_.optionalLocals);
    body_.scopes.pop_back();
}

FlowState LocalScopes::assignmentState() const {
    FlowState state;
    state.assigned.reserve(body_.lateLocals.size());
    for (const Symbol *symbol : body_.lateLocals)
        state.assigned.push_back(symbol->assigned);
    state.narrowed.reserve(body_.optionalLocals.size());
    for (const Symbol *symbol : body_.optionalLocals)
        state.narrowed.push_back(symbol->narrowed);
    return state;
}

// A state taken earlier may be shorter: locals declared since then are left as they are.
void LocalScopes::restoreAssignments(const FlowState &state) {
    for (size_t i = 0; i < state.assigned.size() && i < body_.lateLocals.size(); ++i)
        body_.lateLocals[i]->assigned = state.assigned[i];
    restoreFacts(state);
}

// After two paths: assigned (and known not null) only where both are. A path that never reaches
// the join (it returned or jumped) does not count: pass `reaches = false`.
void LocalScopes::mergeAssignments(const FlowState &first, bool firstReaches,
                                   const FlowState &second, bool secondReaches) {
    for (size_t i = 0; i < body_.lateLocals.size(); ++i) {
        bool a = i < first.assigned.size() ? first.assigned[i] : body_.lateLocals[i]->assigned;
        bool b = i < second.assigned.size() ? second.assigned[i] : body_.lateLocals[i]->assigned;
        if (!firstReaches)
            a = true;
        if (!secondReaches)
            b = true;
        body_.lateLocals[i]->assigned = (firstReaches || secondReaches) ? (a && b) : true;
    }
    for (size_t i = 0; i < body_.optionalLocals.size(); ++i) {
        Symbol &symbol = *body_.optionalLocals[i];
        bool a = i < first.narrowed.size() ? first.narrowed[i] : symbol.narrowed;
        bool b = i < second.narrowed.size() ? second.narrowed[i] : symbol.narrowed;
        if (!firstReaches && secondReaches && compilerMutation() != 1443) // mutation 1443
            a = true;
        if (!secondReaches && firstReaches && compilerMutation() != 1443)
            b = true;
        symbol.narrowed = a && b;
    }
}

const Symbol *LocalScopes::lookup(const std::string &name) const {
    for (auto it = body_.scopes.rbegin(); it != body_.scopes.rend(); ++it) {
        auto found = it->find(name);
        if (found != it->end())
            return &found->second;
    }
    return nullptr;
}

// #332: shadowing is allowed. Only the innermost scope is searched for a clash; `lookup` finds the
// innermost declaration. The parameters and the top level of the body share one scope (C++ rule),
// so redeclaring a parameter there stays an error; an inner block may shadow it.
bool LocalScopes::declare(const SyntaxNode &node, const std::string &name, Symbol symbol) {
    bool clash = body_.scopes.back().count(name) != 0;
    if (compilerMutation() == 16) // mutation 16: the old rule, no shadowing at all
        clash = lookup(name) != nullptr;
    if (clash) {
        const Symbol *existing = lookup(name);
        if (existing != nullptr && existing->isParameter)
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "`" + name + "` is already a parameter of this function",
                   "declare it in an inner block or use a different name");
        else
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "`" + name + "` is already declared in this scope");
        return false;
    }
    symbol.id = ++symbolCounter_;
    symbol.declaredAt = &node;
    Symbol &declared = body_.scopes.back()[name];
    declared = symbol;
    trackOptional(declared, name);
    if (program_.editor)
        program_.record.declaredTypes[&node] = symbol.type;
    return true;
}

const Symbol *LocalScopes::resolveName(const SyntaxNode &at, const std::string &name, bool writes) {
    if (context_.isProbe(name))
        context_.probe(Probe::Kind::Name);
    for (size_t depth = body_.scopes.size(); depth-- > 0;) {
        auto found = body_.scopes[depth].find(name);
        if (found == body_.scopes[depth].end())
            continue;
        captureName(at, name, found->second, depth, writes);
        if (!writes)
            nameReads_[&at] = found->second.id;
        if (program_.editor && compilerMutation() != 283) // mutation 283: uses are not recorded
            program_.record.localUses[&at] = found->second.declaredAt;
        return &found->second;
    }
    return nullptr;
}

const ModuleValueInfo *LocalScopes::findModuleValue(const std::string &name) const {
    auto found = module_->values.find(name);
    return found == module_->values.end() ? nullptr : found->second;
}

// Reads of a variable that a lambda assigns: see TypedProgram::sharedReads.
void LocalScopes::finishSharedReads() {
    for (const auto &[node, id] : nameReads_)
        if (lambdaWrites_.count(id) != 0 && compilerMutation() != 80) // mutation 80
            program_.sharedReads.insert(node);
}

bool LocalScopes::inConstructor() const {
    return body_.function.current != nullptr && body_.function.current->isConstructor &&
           body_.lambdas.empty();
}

Symbol *LocalScopes::constructorSlot(const std::string &name) {
    if (!inConstructor() || body_.scopes.empty())
        return nullptr;
    auto found = body_.scopes.front().find(name);
    return found == body_.scopes.front().end() ? nullptr : &found->second;
}

// Own fields without a default (an opt field starts as null) and, with a base whose constructor
// takes arguments, the base part ("super") start unassigned.
void LocalScopes::beginConstructor(FunctionInfo &info) {
    const StructInfo &type = *info.methodOf;
    const ClassInfo &details = *type.classInfo;
    auto addSlot = [&](const std::string &name) {
        Symbol symbol{Ty::Void, false, false};
        symbol.late = true;
        symbol.assigned = false;
        symbol.id = ++symbolCounter_;
        body_.scopes.back()[name] = symbol;
        body_.lateLocals.push_back(&body_.scopes.back()[name]);
    };
    for (size_t i = 0; i < type.fields.size(); ++i)
        if (details.fieldOwner[i] == &type && details.fieldDefaults[i] == nullptr &&
            !type.fields[i].type.is(TyKind::Optional))
            addSlot(slotName(type.fields[i].name));
    const StructInfo *base = details.base;
    if (base != nullptr && base->classInfo->constructor != nullptr &&
        !base->classInfo->constructor->parameters.empty())
        addSlot("super");
}

// At the end of a constructor and at each `return` in it.
void LocalScopes::checkConstructorComplete(const SyntaxNode &at) {
    std::string missing;
    for (const auto &[name, symbol] : body_.scopes.front())
        if (symbol.late && !symbol.assigned && (name == "super" || name.rfind("this.", 0) == 0))
            missing += (missing.empty() ? "" : ", ") + name;
    if (!missing.empty() && compilerMutation() != 85) // mutation 85: an unassigned field passes
        report(DiagnosticCode::UninitializedVariable, at,
               "the constructor of `" + body_.function.current->methodOf->name +
                   "` can end without assigning: " + missing,
               "assign every field (and call `super(...)`) on every path");
}

// The name lives in body_.scopes[depth]: every lambda whose scopes start above it captures it.
void LocalScopes::captureName(const SyntaxNode &at, const std::string &name, const Symbol &symbol,
                              size_t depth, bool writes) {
    bool captured = false;
    for (size_t i = body_.lambdas.size(); i-- > 0 && body_.lambdas[i].scopeBase > depth;) {
        captured = true;
        FunctionInfo &lambda = *body_.lambdas[i].info;
        bool known = false;
        for (const auto &capture : lambda.captures)
            known = known || capture.name == name;
        if (!known)
            lambda.captures.push_back({name, symbol.type});
        if (body_.lambdas[i].callback)
            boxCapture(at, name, symbol);
    }
    if (!captured)
        return;
    if (symbol.late && !symbol.assigned && compilerMutation() != 79) { // mutation 79
        report(DiagnosticCode::UninitializedVariable, at,
               "`" + name + "` is used by a " +
                   (body_.lambdas.back().info->isDefer ? "`defer`" : "lambda") +
                   " before it is assigned on every path",
               body_.lambdas.back().info->isDefer
                   ? "assign it before the `defer`"
                   : "assign it before the call that receives the lambda");
    }
    if (symbol.isParameter && !symbol.type.is(TyKind::Function))
        symbol.owner->capturedParameters[symbol.parameterIndex] = true;
    if (writes)
        lambdaWrites_.insert(symbol.id);
}

// A variable an `onMessage` callback captures lives in a heap cell; every other use of it, other
// lambdas included, goes through that cell (K-125/5). A `lock` variable cannot move to the heap.
void LocalScopes::boxCapture(const SyntaxNode &at, const std::string &name, const Symbol &symbol) {
    const SyntaxNode *declaration = symbol.declaredAt;
    bool movable = declaration != nullptr && !symbol.type.is(TyKind::Function) &&
                   (symbol.isParameter || declaration->kind == NodeKind::Declarator ||
                    declaration->kind == NodeKind::ForEachStatement ||
                    declaration->kind == NodeKind::ForEachValue ||
                    declaration->kind == NodeKind::ForEachExpression);
    if (!movable) {
        report(DiagnosticCode::NotSupportedYet, at,
               "an `onMessage` callback cannot capture `" + name + "` yet",
               "copy it into a `let` with a value and capture that");
        return;
    }
    program_.boxedDeclarations.insert(declaration);
}

std::string LocalScopes::slotName(const std::string &field) { return "this." + field; }

} // namespace saqut::compiler
