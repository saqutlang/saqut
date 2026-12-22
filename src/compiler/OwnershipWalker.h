// The flow state and the walker of the ownership analysis (DECISIONS.md K-120/18, 24). Internal to
// Ownership*.cpp.
#pragma once

#include "compiler/CompilerMutation.h"
#include "compiler/Ownership.h"
#include <algorithm>
#include <string>
#include <vector>

namespace saqut::compiler::ownership {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

struct Variable {
    std::string name;
    bool owned = false;
    bool parameter = false;
    const char *movedBy = nullptr;            // "send" / "spawn" once it was moved on some path
    bool frozen = false;                      // shared on some path: read only from here
    bool frozenAlways = false;                // shared on every path: already checked
    std::vector<const SyntaxNode *> frozenBy; // the `share` arguments that froze it on some path
    int lock = 0; // it refers into the value of this `lock` block (K-121/13)
};

struct State {
    std::vector<Variable> variables; // in declaration order: a scope is a suffix
    bool reachable = true;
};

// The join of two paths: moved on one of them is moved, owned only when owned on both.
inline void merge(State &into, const State &other) {
    if (!other.reachable)
        return;
    if (!into.reachable) {
        size_t size = into.variables.size();
        into = other;
        into.variables.resize(std::min(size, into.variables.size()));
        return;
    }
    for (size_t i = 0; i < into.variables.size() && i < other.variables.size(); ++i) {
        into.variables[i].owned = into.variables[i].owned && other.variables[i].owned;
        into.variables[i].frozen = into.variables[i].frozen || other.variables[i].frozen;
        into.variables[i].frozenAlways =
            into.variables[i].frozenAlways && other.variables[i].frozenAlways;
        for (const SyntaxNode *site : other.variables[i].frozenBy)
            if (std::find(into.variables[i].frozenBy.begin(), into.variables[i].frozenBy.end(),
                          site) == into.variables[i].frozenBy.end())
                into.variables[i].frozenBy.push_back(site);
        if (into.variables[i].movedBy == nullptr)
            into.variables[i].movedBy = other.variables[i].movedBy;
    }
}

inline bool same(const State &a, const State &b) {
    if (a.reachable != b.reachable || a.variables.size() != b.variables.size())
        return false;
    for (size_t i = 0; i < a.variables.size(); ++i)
        if (a.variables[i].owned != b.variables[i].owned ||
            a.variables[i].frozen != b.variables[i].frozen ||
            a.variables[i].frozenAlways != b.variables[i].frozenAlways ||
            a.variables[i].frozenBy != b.variables[i].frozenBy ||
            a.variables[i].movedBy != b.variables[i].movedBy)
            return false;
    return true;
}

struct Loop {
    State breaks, continues;
};

class Walker {
  public:
    Walker(TypedProgram &program, frontend::DiagnosticSink &sink)
        : program_(program), sink_(sink) {}

    void function(const FunctionInfo &info) {
        state_ = State{};
        loops_.clear();
        lambdaBase_ = 0;
        for (size_t i = 0; i < info.parameters.size(); ++i)
            declare(info.parameterNames[i], !isMovableTy(info.parameters[i]), true);
        walk(*info.node->children[2]);
    }

  private:
    void declare(const std::string &name, bool owned, bool parameter = false) {
        state_.variables.push_back({name, owned, parameter, nullptr});
    }

    int find(std::string_view name) const {
        for (size_t i = state_.variables.size(); i-- > 0;)
            if (state_.variables[i].name == name)
                return static_cast<int>(i);
        return -1;
    }

    // The local a Name expression reads, -1 for a global or anything else.
    int localOf(const SyntaxNode &node) const {
        if (node.kind != NodeKind::Name || program_.valueReads.count(&node) != 0)
            return -1;
        return find(node.text);
    }

    void error(DiagnosticCode code, const SyntaxNode &node, std::string message,
               std::string hint = {}) {
        if (quiet_ == 0)
            sink_.error(code, node.span, std::move(message), std::move(hint));
    }

    void use(const SyntaxNode &node) {
        int index = localOf(node);
        if (index < 0 || state_.variables[index].movedBy == nullptr || !state_.reachable)
            return;
        if (compilerMutation() == 195) // mutation 195: a moved local may be used again
            return;
        error(DiagnosticCode::UseAfterMove, node,
              "`" + std::string(node.text) + "` is used after it was moved by `" +
                  state_.variables[index].movedBy + "`",
              "write `copy` at the send to keep the value");
    }

    Ty typeOf(const SyntaxNode &node) const {
        auto found = program_.types.find(&node);
        return found == program_.types.end() ? Ty::Error : found->second;
    }

    // Is the value of this expression one nobody else holds, as far as this function can tell?
    bool isOwned(const SyntaxNode &node) const;
    static std::string sourceText(const SyntaxNode &node);
    // One argument of `send` / `spawn`.
    void transfer(const SyntaxNode &argument, const char *by);
    bool moveLocal(const SyntaxNode &node, int index, const char *by);

    // A loop: iterate without reporting until the state at its head is stable, then once more with
    // reports. `body` leaves in `state_` the end of one iteration and merges the exit of the
    // condition into `breaks`.
    template <typename Body> void loop(Body body) {
        State head = state_;
        ++quiet_;
        for (int round = 0; round < 8; ++round) {
            State before = head;
            openLoop(head);
            state_ = head;
            body();
            State end = state_;
            merge(end, loops_.back().continues);
            if (compilerMutation() != 198) // mutation 198: the back edge of a loop is forgotten
                merge(head, end);
            loops_.pop_back();
            if (same(before, head))
                break;
        }
        --quiet_;
        openLoop(head);
        state_ = head;
        body();
        State after = loops_.back().breaks;
        loops_.pop_back();
        after.variables.resize(std::min(after.variables.size(), head.variables.size()));
        state_ = after.reachable ? after : head;
    }

    void scoped(const SyntaxNode &node);
    void openLoop(const State &head);
    void branches(const SyntaxNode &node);
    void switchCases(const SyntaxNode &node);
    void walk(const SyntaxNode &node);
    // ---- OwnershipShare.cpp
    int frozenRoot(const SyntaxNode &node) const;
    bool walkFrozenRead(const SyntaxNode &node);
    void share(const SyntaxNode &argument);
    void checkFrozenWrite(const SyntaxNode &target);
    // ---- OwnershipLock.cpp
    void lockBlock(const SyntaxNode &node);
    int derived(const SyntaxNode &node) const;
    bool isFresh(const SyntaxNode &node) const;
    int rootLock(const SyntaxNode &node) const;
    void checkLockStore(const SyntaxNode &node);
    void checkLockCall(const SyntaxNode &node);
    void checkLockResult(const SyntaxNode &node);
    void checkLockLambda(const SyntaxNode &node);
    void escape(const SyntaxNode &node, const std::string &what);
    void declaratorNode(const SyntaxNode &node);
    void assignment(const SyntaxNode &node);
    void forLoop(const SyntaxNode &node);
    void forEachLoop(const SyntaxNode &node);
    void lambda(const SyntaxNode &node);
    void call(const SyntaxNode &node);

    TypedProgram &program_;
    frontend::DiagnosticSink &sink_;
    State state_;
    std::vector<Loop> loops_;
    size_t lambdaBase_ = 0; // variables below this index belong to the functions around a lambda
    int quiet_ = 0;
    std::vector<size_t> lockFloors_; // per open `lock` block: the variables declared outside it
};

} // namespace saqut::compiler::ownership
