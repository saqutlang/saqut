// The flow state and the walker of the ownership analysis (DECISIONS.md K-120/18, 24). Internal to
// Ownership*.cpp.
#pragma once

#include "compiler/Ownership.h"
#include "support/CompilerMutation.h"
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace saqut::compiler::ownership {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// A set of `lock` blocks: bit d-1 is the block at nesting depth d. Every depth from 64 on shares
// the last bit, which never counts as one certain lock (strict).
using Locks = uint64_t;
constexpr Locks kDeepLocks = Locks{1} << 63;

inline Locks lockBit(size_t depth) { return depth >= 64 ? kDeepLocks : Locks{1} << (depth - 1); }
inline bool isOneLock(Locks locks) {
    return locks != 0 && (locks & (locks - 1)) == 0 && locks != kDeepLocks;
}

struct Variable {
    std::string name;
    bool owned = false;
    bool parameter = false;
    const char *movedBy = nullptr; // "send" / "spawn" once it was moved on some path
    bool frozen = false;           // shared on some path: read only from here
    bool frozenAlways = false;     // shared on every path: already checked
    Locks locks = 0;               // it may refer into the value of these `lock` blocks (K-121/13)
    Locks sureLocks = 0;   // it refers into them on every path: what may be stored through it
    bool captured = false; // a callback holds it: never moved or shared again, on no path
    bool deferred = false; // a `defer` of an open block reads it: not moved or shared meanwhile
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
        if (compilerMutation() != 260) // mutation 260: a join forgets the other path's lock
            into.variables[i].locks |= other.variables[i].locks;
        if (compilerMutation() != 261) // mutation 261: protected on one path counts as on both
            into.variables[i].sureLocks &= other.variables[i].sureLocks;
        into.variables[i].captured = into.variables[i].captured || other.variables[i].captured;
        into.variables[i].deferred = into.variables[i].deferred || other.variables[i].deferred;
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
            a.variables[i].movedBy != b.variables[i].movedBy ||
            a.variables[i].locks != b.variables[i].locks ||
            a.variables[i].sureLocks != b.variables[i].sureLocks ||
            a.variables[i].captured != b.variables[i].captured ||
            a.variables[i].deferred != b.variables[i].deferred)
            return false;
    return true;
}

struct Loop {
    State breaks, continues;
};

// Where the `yield`s of the innermost value expression go. In a loop a `yield` goes on in the body;
// elsewhere it leaves the expression, like a `break`.
struct ValueExpression {
    State exits;
    bool loop = false;
};

class Walker {
  public:
    Walker(TypedProgram &program, frontend::DiagnosticSink &sink)
        : program_(program), sink_(sink) {}

    void function(const FunctionInfo &info) {
        state_ = State{};
        loops_.clear();
        values_.clear();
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
              isExternHandle(node) ? "the handle belongs to the receiver now: use it before the "
                                     "move, not after"
                                   : "write `copy` at the send to keep the value");
    }

    // `Ad` or `opt<Ad>` of an `extern` block; as an `out` argument it is written and not read.
    bool isExternHandle(const SyntaxNode &node) const {
        Ty type = typeOf(node);
        Ty value = type.is(TyKind::Optional) ? type.element() : type;
        return value.is(TyKind::Struct) && value.structInfo()->externHandle;
    }

    Ty typeOf(const SyntaxNode &node) const {
        auto found = program_.types.find(&node);
        return found == program_.types.end() ? Ty::Error : found->second;
    }

    // Is the value of this expression one nobody else holds, as far as this function can tell?
    bool isOwned(const SyntaxNode &node) const;
    bool yieldsOwned(const SyntaxNode &node) const;
    bool isCopyingConversion(const SyntaxNode &node) const;
    static bool isValueExpression(NodeKind kind);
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
        // Ends: a round only moves the head one way (bits of `locks`, `frozen`, `captured`,
        // `movedBy` appear; `owned`, `frozenAlways`, `sureLocks` disappear), and there are finitely
        // many of them.
        for (int round = 0;; ++round) {
            if (compilerMutation() == 263 && round == 8) // mutation 263: give up after 8 rounds
                break;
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
    // An `if` / `switch` / `else` / `catch` whose blocks may `yield`: the paths meet after it.
    template <typename Body> void leftByYield(Body body) {
        values_.push_back({state_, false});
        values_.back().exits.reachable = false;
        body();
        State exits = std::move(values_.back().exits);
        values_.pop_back();
        merge(state_, exits);
    }
    template <typename Body> void yieldingLoop(Body body) {
        values_.push_back({{}, true});
        body();
        values_.pop_back();
    }
    void branches(const SyntaxNode &node);
    void conditional(const SyntaxNode &first, const SyntaxNode &maybe);
    void changedByLambda(size_t index, bool captured);
    void switchCases(const SyntaxNode &node);
    void walk(const SyntaxNode &node);
    void walkNode(const SyntaxNode &node);
    void deferStatement(const SyntaxNode &node);
    bool heldByDefer(const SyntaxNode &node, int index);
    void loopStatement(const SyntaxNode &node);
    // ---- OwnershipShare.cpp
    int frozenRoot(const SyntaxNode &node) const;
    bool walkFrozenRead(const SyntaxNode &node);
    void share(const SyntaxNode &argument);
    void checkFrozenWrite(const SyntaxNode &target);
    // ---- OwnershipLock.cpp
    void lockBlock(const SyntaxNode &node);
    Locks derived(const SyntaxNode &node) const;
    Locks surely(const SyntaxNode &node) const;
    Locks surelyPart(const SyntaxNode &node) const;
    Locks floorLocks(size_t index) const;
    size_t lockFloor(Locks locks) const;
    bool isFresh(const SyntaxNode &node) const;
    int rootLocal(const SyntaxNode &node) const;
    void checkLockStore(const SyntaxNode &node);
    void checkLockRebind(const SyntaxNode &node);
    void rebindLocks(int index, const SyntaxNode &value);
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
    std::vector<ValueExpression> values_;
    size_t lambdaBase_ = 0; // variables below this index belong to the functions around a lambda
    bool inDefer_ = false; // ... and the innermost of them is the body of a `defer`
    int quiet_ = 0;
    // locals the earlier arguments of the open `spawn`s moved
    std::vector<int> movedArguments_;
    std::vector<size_t> lockFloors_; // per open `lock` block: the variables declared outside it
    // Outer variables a lambda body gave away: (index, held for good by a callback). Applied when
    // the walk leaves the lambda, whatever path inside it did it.
    std::vector<std::pair<size_t, bool>> lambdaEffects_;
};

} // namespace saqut::compiler::ownership
