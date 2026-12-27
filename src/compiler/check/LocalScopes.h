// The names visible in the body being checked: nested scopes, definite assignment of late
// locals, lambda captures and the slots a constructor has to fill.
#pragma once

#include "compiler/check/CheckContext.h"
#include "compiler/check/NullFacts.h"
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

class LocalScopes : private CheckerPart {
  public:
    explicit LocalScopes(CheckContext &context) : CheckerPart(context) {}

    // The name of the slot a constructor has to assign for an own field.
    static std::string slotName(const std::string &field);
    void pushScope() { body_.scopes.emplace_back(); }
    void popScope(); // also forgets the scope's late locals
    FlowState assignmentState() const;
    void restoreAssignments(const FlowState &state);
    void mergeAssignments(const FlowState &first, bool firstReaches, const FlowState &second,
                          bool secondReaches);
    // The opt narrowing (check/NullFacts.cpp).
    void trackOptional(Symbol &symbol, const std::string &name);
    NullFacts factsOf(const frontend::SyntaxNode &condition) const;
    void applyFacts(const std::vector<Symbol *> &facts);
    void restoreFacts(const FlowState &state);
    void meetFacts(const FlowState &state);
    void forgetAssigned(const frontend::SyntaxNode &node);
    void forgetAssigned(const std::string &name);
    void enterDeferredBody(bool callback, std::vector<Symbol *> &blocked);
    void leaveDeferredBody(const std::vector<Symbol *> &blocked);
    Symbol *lookupLocal(const std::string &name) const {
        return const_cast<Symbol *>(lookup(name));
    }
    const Symbol *lookup(const std::string &name) const;
    bool declare(const frontend::SyntaxNode &node, const std::string &name, Symbol symbol);
    // lookup + lambda capture bookkeeping; `writes`: the name is an assignment target
    const Symbol *resolveName(const frontend::SyntaxNode &at, const std::string &name, bool writes);
    const ModuleValueInfo *findModuleValue(const std::string &name) const;
    void finishSharedReads();
    bool inConstructor() const;
    Symbol *constructorSlot(const std::string &name);
    void beginConstructor(FunctionInfo &info);
    void checkConstructorComplete(const frontend::SyntaxNode &at);

  private:
    void captureName(const frontend::SyntaxNode &at, const std::string &name, const Symbol &symbol,
                     size_t depth, bool writes);
    void boxCapture(const frontend::SyntaxNode &at, const std::string &name, const Symbol &symbol);

    const AssignedNames &assignedIn(const frontend::SyntaxNode &node) const;

    uint32_t symbolCounter_ = 0;
    mutable std::unordered_map<const frontend::SyntaxNode *, AssignedNames> assignedCache_;
    std::unordered_map<const frontend::SyntaxNode *, uint32_t> nameReads_; // Name node -> symbol id
    std::unordered_set<uint32_t> lambdaWrites_; // symbols a lambda assigns
};

} // namespace saqut::compiler
