// The ownership rule of the thread boundary (DECISIONS.md K-120/18, 24): "you cannot give away what
// you do not own". A function owns a primitive, and a struct or array that it made itself (a
// literal, `T.create`, `copy`) or took from a channel. A struct or array that came from a
// parameter, a field, an element, a call or another variable is borrowed. `send` / `spawn` of an
// owned local moves it: any later use on any path is an error. The analysis looks at one function
// body only; aliases it cannot see are caught at run time (rt_transfer_check).
#include "compiler/Ownership.h"
#include "compiler/CompilerMutation.h"

#include <algorithm>
#include <string>
#include <vector>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

struct Variable {
    std::string name;
    bool owned = false;
    bool parameter = false;
    const char *movedBy = nullptr; // "send" / "spawn" once it was moved on some path
};

struct State {
    std::vector<Variable> variables; // in declaration order: a scope is a suffix
    bool reachable = true;
};

// The join of two paths: moved on one of them is moved, owned only when owned on both.
void merge(State &into, const State &other) {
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
        if (into.variables[i].movedBy == nullptr)
            into.variables[i].movedBy = other.variables[i].movedBy;
    }
}

bool same(const State &a, const State &b) {
    if (a.reachable != b.reachable || a.variables.size() != b.variables.size())
        return false;
    for (size_t i = 0; i < a.variables.size(); ++i)
        if (a.variables[i].owned != b.variables[i].owned ||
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
    bool isOwned(const SyntaxNode &node) const {
        if (compilerMutation() == 196) // mutation 196: every expression counts as owned
            return true;
        switch (node.kind) {
        case NodeKind::StructLiteral:
        case NodeKind::ArrayLiteral:
        case NodeKind::CopyArgument:
        case NodeKind::Null:
            return true;
        case NodeKind::Paren:
        case NodeKind::MoveArgument:
            return isOwned(*node.children[0]);
        case NodeKind::Binary:
            return node.text == "??" && isOwned(*node.children[0]) && isOwned(*node.children[1]);
        case NodeKind::Call: {
            const SyntaxNode &callee = *node.children[0];
            if (callee.kind != NodeKind::Member)
                return false;
            auto builtin = program_.builtinMembers.find(&callee);
            if (builtin != program_.builtinMembers.end() &&
                builtin->second == BuiltinMember::TypeCreate)
                return true;
            return callee.text == "receive" && isChannelTy(typeOf(*callee.children[0]));
        }
        default:
            return false;
        }
    }

    static std::string sourceText(const SyntaxNode &node) {
        if (node.kind == NodeKind::Name)
            return std::string(node.text);
        if (node.kind == NodeKind::Member) {
            std::string base = sourceText(*node.children[0]);
            if (base != "this value")
                return base + "." + std::string(node.text);
        }
        return "this value";
    }

    // One argument of `send` / `spawn`.
    void transfer(const SyntaxNode &argument, const char *by) {
        bool isCopy = argument.kind == NodeKind::CopyArgument;
        bool isMove = argument.kind == NodeKind::MoveArgument;
        const SyntaxNode *value = &argument;
        while (value->kind == NodeKind::Paren || value->kind == NodeKind::MoveArgument ||
               value->kind == NodeKind::CopyArgument)
            value = value->children[0];
        walk(*value);
        if (isCopy)
            return;
        int index = localOf(*value);
        if (!isMovableTy(typeOf(argument))) {
            if (isMove && index >= 0)
                moveLocal(*value, index, by);
            return;
        }
        std::string text = sourceText(*value);
        if (index >= 0) {
            const Variable &variable = state_.variables[index];
            if (!variable.owned &&
                compilerMutation() != 197) { // mutation 197: borrowed values may be moved
                if (isMove)
                    error(DiagnosticCode::MoveNotOwned, argument,
                          std::string("cannot `move` the borrowed ") +
                              (variable.parameter ? "parameter" : "value") + " `" + text + "`",
                          "write `copy " + text + "`");
                else
                    error(DiagnosticCode::SendNotOwned, argument,
                          "`" + text + "` is borrowed; write `copy " + text + "`");
                return;
            }
            if (moveLocal(*value, index, by) && quiet_ == 0)
                program_.transfers[&argument] = Transfer::MoveLocal;
            return;
        }
        if (!isOwned(*value) && compilerMutation() != 197) {
            error(isMove ? DiagnosticCode::MoveNotOwned : DiagnosticCode::SendNotOwned, argument,
                  "`" + text + "` is not owned here; write `copy " + text + "`");
            return;
        }
        if (quiet_ == 0)
            program_.transfers[&argument] = Transfer::Temporary;
    }

    bool moveLocal(const SyntaxNode &node, int index, const char *by) {
        if (static_cast<size_t>(index) < lambdaBase_) {
            error(DiagnosticCode::MoveNotOwned, node,
                  "a lambda cannot move `" + std::string(node.text) +
                      "`, a variable of the enclosing function",
                  "write `copy`");
            return false;
        }
        state_.variables[index].movedBy = by;
        return true;
    }

    void scoped(const SyntaxNode &node) {
        size_t mark = state_.variables.size();
        walk(node);
        state_.variables.resize(mark);
    }

    void openLoop(const State &head) {
        loops_.push_back({head, head});
        loops_.back().breaks.reachable = loops_.back().continues.reachable = false;
    }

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
            merge(head, end);
            loops_.pop_back();
            if (same(before, head) ||
                compilerMutation() == 198) // mutation 198: the back edge is forgotten
                break;
        }
        --quiet_;
        openLoop(head);
        state_ = compilerMutation() == 198 ? state_ : head;
        body();
        State after = loops_.back().breaks;
        loops_.pop_back();
        after.variables.resize(std::min(after.variables.size(), head.variables.size()));
        state_ = after.reachable ? after : head;
    }

    void branches(const SyntaxNode &node) {
        walk(*node.children[0]);
        State before = state_;
        scoped(*node.children[1]);
        State after = state_;
        state_ = before;
        for (size_t i = 2; i < node.children.size(); ++i)
            scoped(*node.children[i]);
        merge(state_, after);
    }

    void switchCases(const SyntaxNode &node) {
        walk(*node.children[0]);
        State before = state_, result = state_;
        for (size_t i = 1; i < node.children.size(); ++i) {
            state_ = before;
            scoped(*node.children[i]);
            merge(result, state_);
        }
        state_ = result;
    }

    void walk(const SyntaxNode &node) {
        switch (node.kind) {
        case NodeKind::Name:
            use(node);
            return;
        case NodeKind::Block: {
            size_t mark = state_.variables.size();
            for (const SyntaxNode *child : node.children)
                walk(*child);
            state_.variables.resize(mark);
            return;
        }
        case NodeKind::Declarator: {
            bool owned = !isMovableTy(typeOf(node));
            if (node.children.size() > 1) {
                walk(*node.children[1]);
                owned = owned || isOwned(*node.children[1]);
            }
            declare(std::string(node.text), owned);
            return;
        }
        case NodeKind::Assignment: {
            const SyntaxNode &target = *node.children[0];
            walk(*node.children[1]);
            int index = localOf(target);
            if (index >= 0 && node.text == "=") {
                state_.variables[index].movedBy = nullptr;
                state_.variables[index].owned =
                    !isMovableTy(typeOf(target)) || isOwned(*node.children[1]);
            } else {
                walk(target);
            }
            return;
        }
        case NodeKind::IfStatement:
        case NodeKind::IfExpression:
            branches(node);
            return;
        case NodeKind::SwitchStatement:
        case NodeKind::SwitchExpression:
            switchCases(node);
            return;
        case NodeKind::WhileStatement:
        case NodeKind::WhileExpression:
            loop([&] {
                walk(*node.children[0]);
                merge(loops_.back().breaks, state_);
                scoped(*node.children[1]);
            });
            return;
        case NodeKind::ForStatement:
        case NodeKind::ForExpression: {
            size_t mark = state_.variables.size();
            walk(*node.children[0]);
            loop([&] {
                walk(*node.children[1]);
                merge(loops_.back().breaks, state_);
                scoped(*node.children[3]);
                walk(*node.children[2]);
            });
            state_.variables.resize(mark);
            return;
        }
        case NodeKind::ForEachStatement:
        case NodeKind::ForEachExpression: {
            walk(*node.children[1]);
            bool fromChannel = program_.channelLoops.count(&node) != 0;
            Ty sequence = typeOf(*node.children[1]);
            bool owned =
                fromChannel || !(sequence.is(TyKind::Array) && isMovableTy(sequence.element()));
            loop([&] {
                merge(loops_.back().breaks, state_);
                size_t mark = state_.variables.size();
                declare(std::string(node.text), owned);
                walk(*node.children[2]);
                state_.variables.resize(mark);
            });
            return;
        }
        case NodeKind::Break:
        case NodeKind::Continue:
            if (!loops_.empty())
                merge(node.kind == NodeKind::Break ? loops_.back().breaks : loops_.back().continues,
                      state_);
            state_.reachable = false;
            return;
        case NodeKind::Return:
            for (const SyntaxNode *child : node.children)
                walk(*child);
            state_.reachable = false;
            return;
        case NodeKind::Lambda: {
            State before = state_;
            size_t base = lambdaBase_;
            lambdaBase_ = state_.variables.size();
            auto found = program_.lambdaInfos.find(&node);
            if (found != program_.lambdaInfos.end()) {
                const FunctionInfo &lambda = *found->second;
                for (size_t i = 0; i < lambda.parameters.size(); ++i)
                    declare(lambda.parameterNames[i], !isMovableTy(lambda.parameters[i]), true);
                walk(*node.children[2]);
            }
            lambdaBase_ = base;
            state_ = before;
            return;
        }
        case NodeKind::Call: {
            bool send = program_.sendCalls.count(&node) != 0;
            bool spawn = program_.spawns.count(&node) != 0;
            walk(*node.children[0]);
            for (size_t i = 1; i < node.children.size(); ++i) {
                if (send || spawn)
                    transfer(*node.children[i], send ? "send" : "spawn");
                else
                    walk(*node.children[i]);
            }
            return;
        }
        default:
            for (const SyntaxNode *child : node.children)
                if (child != nullptr)
                    walk(*child);
            return;
        }
    }

    TypedProgram &program_;
    frontend::DiagnosticSink &sink_;
    State state_;
    std::vector<Loop> loops_;
    size_t lambdaBase_ = 0; // variables below this index belong to the functions around a lambda
    int quiet_ = 0;
};

} // namespace

void checkOwnership(TypedProgram &program, frontend::DiagnosticSink &sink) {
    if (program.sendCalls.empty() && program.spawns.empty())
        return; // a program without threads pays nothing
    Walker walker(program, sink);
    for (auto &info : program.functions)
        if (!info->module->isStandard && info->node != nullptr)
            walker.function(*info);
    for (auto &info : program.methods)
        if (!info->module->isStandard && info->node->children[2]->kind == NodeKind::Block)
            walker.function(*info);
}

} // namespace saqut::compiler
