// Type checker: definite assignment of late-initialized locals (DECISIONS.md K-10, DECISIONS.md
// L-1.2). `let x : T;` may be read only where every path has assigned it. The state is one flag per
// late local; branches are merged with AND, a loop body or an `else` block may not run, so what
// they assign does not count after them.
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

std::vector<bool> TypeChecker::assignmentState() const {
    std::vector<bool> state;
    state.reserve(body_.lateLocals.size());
    for (const Symbol *symbol : body_.lateLocals)
        state.push_back(symbol->assigned);
    return state;
}

// A state taken earlier may be shorter: locals declared since then are left as they are.
void TypeChecker::restoreAssignments(const std::vector<bool> &state) {
    for (size_t i = 0; i < state.size() && i < body_.lateLocals.size(); ++i)
        body_.lateLocals[i]->assigned = state[i];
}

// After two paths: assigned only where both assigned. A path that never reaches the join (it
// returned or jumped) does not count: pass `reaches = false`.
void TypeChecker::mergeAssignments(const std::vector<bool> &first, bool firstReaches,
                                   const std::vector<bool> &second, bool secondReaches) {
    for (size_t i = 0; i < body_.lateLocals.size(); ++i) {
        bool a = i < first.size() ? first[i] : body_.lateLocals[i]->assigned;
        bool b = i < second.size() ? second[i] : body_.lateLocals[i]->assigned;
        if (!firstReaches)
            a = true;
        if (!secondReaches)
            b = true;
        body_.lateLocals[i]->assigned = (firstReaches || secondReaches) ? (a && b) : true;
    }
}

void TypeChecker::popScope() {
    const auto &scope = body_.scopes.back();
    std::vector<Symbol *> kept;
    for (Symbol *symbol : body_.lateLocals) {
        bool inScope = false;
        for (const auto &entry : scope)
            if (&entry.second == symbol)
                inScope = true;
        if (!inScope)
            kept.push_back(symbol);
    }
    body_.lateLocals = std::move(kept);
    body_.scopes.pop_back();
}

} // namespace saqut::compiler
