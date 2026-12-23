// The names visible in the body being checked: nested scopes, definite assignment of late
// locals, lambda captures and the slots a constructor has to fill.
#pragma once

#include "compiler/check/CheckContext.h"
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
    void popScope(); // TypeCheckerFlow.cpp: also forgets the scope's late locals
    std::vector<bool> assignmentState() const;
    void restoreAssignments(const std::vector<bool> &state);
    void mergeAssignments(const std::vector<bool> &first, bool firstReaches,
                          const std::vector<bool> &second, bool secondReaches);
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

    uint32_t symbolCounter_ = 0;
    std::unordered_map<const frontend::SyntaxNode *, uint32_t> nameReads_; // Name node -> symbol id
    std::unordered_set<uint32_t> lambdaWrites_; // symbols a lambda assigns
};

} // namespace saqut::compiler
