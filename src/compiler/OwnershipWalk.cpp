// The walk of one function body: branches, loops, lambdas and the statements that change the state
// (DECISIONS.md K-120/18).
#include "compiler/OwnershipWalker.h"

#include <utility>

namespace saqut::compiler::ownership {

void Walker::scoped(const SyntaxNode &node) {
    size_t mark = state_.variables.size();
    walk(node);
    state_.variables.resize(mark);
}

void Walker::openLoop(const State &head) {
    loops_.push_back({head, head});
    loops_.back().breaks.reachable = loops_.back().continues.reachable = false;
}

void Walker::branches(const SyntaxNode &node) {
    walk(*node.children[0]);
    State before = state_;
    scoped(*node.children[1]);
    State after = state_;
    state_ = before;
    for (size_t i = 2; i < node.children.size(); ++i)
        scoped(*node.children[i]);
    merge(state_, after);
}

// `maybe` runs on some paths only: the block of `else` / `catch`, the right side of `??` `&&` `||`.
void Walker::conditional(const SyntaxNode &first, const SyntaxNode &maybe) {
    walk(first);
    State before = state_;
    scoped(maybe);
    if (compilerMutation() != 264) // mutation 264: the skipped path is forgotten
        merge(state_, before);
}

void Walker::switchCases(const SyntaxNode &node) {
    walk(*node.children[0]);
    State before = state_, result = state_;
    for (size_t i = 1; i < node.children.size(); ++i) {
        state_ = before;
        scoped(*node.children[i]);
        merge(result, state_);
    }
    state_ = result;
}

void Walker::loopStatement(const SyntaxNode &node) {
    if (node.kind == NodeKind::ForStatement || node.kind == NodeKind::ForExpression)
        forLoop(node);
    else if (node.kind == NodeKind::ForEachStatement || node.kind == NodeKind::ForEachExpression)
        forEachLoop(node);
    else
        loop([&] {
            walk(*node.children[0]);
            merge(loops_.back().breaks, state_);
            scoped(*node.children[1]);
        });
}

// The `defer`s of a block, a loop or a branch have run when it is left: what they held is free
// again.
void Walker::walk(const SyntaxNode &node) {
    bool closes = node.kind == NodeKind::Block || node.kind == NodeKind::IfStatement ||
                  node.kind == NodeKind::SwitchStatement || node.kind == NodeKind::WhileStatement ||
                  node.kind == NodeKind::ForStatement || node.kind == NodeKind::ForEachStatement ||
                  isValueExpression(node.kind);
    if (!closes)
        return walkNode(node);
    std::vector<bool> before;
    for (const Variable &variable : state_.variables)
        before.push_back(variable.deferred);
    walkNode(node);
    for (size_t i = 0; i < state_.variables.size() && i < before.size(); ++i)
        state_.variables[i].deferred = before[i];
}

// The body is walked like a lambda's, then the outer locals it reads are held until the block ends.
void Walker::deferStatement(const SyntaxNode &node) {
    lambda(node);
    auto found = program_.lambdaInfos.find(&node);
    if (found == program_.lambdaInfos.end())
        return;
    for (const auto &capture : found->second->captures)
        if (int index = find(capture.name); index >= 0)
            state_.variables[index].deferred = compilerMutation() != 1341; // mutation 1341
}

bool Walker::heldByDefer(const SyntaxNode &node, int index) {
    if (!state_.variables[index].deferred)
        return false;
    error(DiagnosticCode::MoveNotOwned, node,
          "`" + std::string(node.text) + "` cannot be given away: a `defer` above reads it later",
          "write `copy " + std::string(node.text) + "`");
    return true;
}

void Walker::walkNode(const SyntaxNode &node) {
    if (walkFrozenRead(node))
        return;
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
    case NodeKind::OutArgument:
        if (!isExternHandle(node)) // C reads a number or bool before it writes it
            walk(*node.children[0]);
        return;
    case NodeKind::Declarator:
        declaratorNode(node);
        return;
    case NodeKind::Assignment:
        assignment(node);
        return;
    case NodeKind::IfStatement:
        branches(node);
        return;
    case NodeKind::IfExpression:
        leftByYield([&] { branches(node); });
        return;
    case NodeKind::SwitchStatement:
        switchCases(node);
        return;
    case NodeKind::SwitchExpression:
        leftByYield([&] { switchCases(node); });
        return;
    case NodeKind::WhileStatement:
    case NodeKind::ForStatement:
    case NodeKind::ForEachStatement:
        loopStatement(node);
        return;
    case NodeKind::WhileExpression:
    case NodeKind::ForExpression:
    case NodeKind::ForEachExpression:
        yieldingLoop([&] { loopStatement(node); });
        return;
    case NodeKind::Break:
    case NodeKind::Continue:
        if (!loops_.empty())
            merge(node.kind == NodeKind::Break ? loops_.back().breaks : loops_.back().continues,
                  state_);
        state_.reachable = false;
        return;
    case NodeKind::Yield:
    case NodeKind::Return:
        checkLockResult(node);
        for (const SyntaxNode *child : node.children)
            walk(*child);
        if (node.kind == NodeKind::Yield) {
            if (values_.empty() || values_.back().loop)
                return;
            if (compilerMutation() != 270) // mutation 270: a nested `yield` falls through
                merge(values_.back().exits, state_);
            else
                return;
        }
        state_.reachable = false;
        return;
    case NodeKind::Lambda:
        lambda(node);
        return;
    case NodeKind::Defer:
        deferStatement(node);
        return;
    case NodeKind::Call:
        checkLockCall(node);
        call(node);
        return;
    case NodeKind::New:
        checkLockCall(node);
        if (program_.sendCalls.count(&node) != 0) // `mutex<T>(v)`
            transfer(*node.children[1], "mutex");
        else
            for (size_t i = 1; i < node.children.size(); ++i)
                walk(*node.children[i]);
        return;
    case NodeKind::LockStatement:
        lockBlock(node);
        return;
    case NodeKind::Else:
    case NodeKind::Catch:
        leftByYield([&] { conditional(*node.children[0], *node.children[1]); });
        return;
    case NodeKind::Binary:
        if (node.text == "??" || node.text == "&&" || node.text == "||") {
            conditional(*node.children[0], *node.children[1]);
            return;
        }
        for (const SyntaxNode *child : node.children)
            walk(*child);
        return;
    default:
        for (const SyntaxNode *child : node.children)
            if (child != nullptr)
                walk(*child);
        return;
    }
}

void Walker::declaratorNode(const SyntaxNode &node) {
    bool owned = !isMovableTy(typeOf(node));
    if (node.children.size() > 1) {
        walk(*node.children[1]);
        owned = owned || isOwned(*node.children[1]);
    }
    Locks locks = 0, sure = 0;
    if (node.children.size() > 1) {
        locks = derived(*node.children[1]);
        sure = surely(*node.children[1]);
    }
    declare(std::string(node.text), owned);
    state_.variables.back().locks = locks;
    state_.variables.back().sureLocks = sure;
}

void Walker::assignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    walk(*node.children[1]);
    checkLockStore(node);
    int moved = localOf(target);
    // the thread takes the local's value; an assignment in the same argument list would take it
    // away from under the `spawn`
    if (moved >= 0 && state_.reachable &&
        std::find(movedArguments_.begin(), movedArguments_.end(), moved) != movedArguments_.end() &&
        compilerMutation() != 894) // mutation 894: a moved argument may be assigned
        error(DiagnosticCode::UseAfterMove, target,
              "`" + std::string(target.text) +
                  "` is assigned after an earlier argument moved it to `spawn`",
              "compute the later argument on its own line first");
    checkFrozenWrite(target);
    int index = localOf(target);
    if (index >= 0 && node.text == "=") {
        state_.variables[index].movedBy = nullptr;
        state_.variables[index].frozen = state_.variables[index].frozenAlways = false;
        state_.variables[index].owned = !isMovableTy(typeOf(target)) || isOwned(*node.children[1]);
        if (static_cast<size_t>(index) < lambdaBase_ && !state_.variables[index].owned)
            changedByLambda(index, false);
    } else {
        walk(target);
    }
}

void Walker::forLoop(const SyntaxNode &node) {
    size_t mark = state_.variables.size();
    walk(*node.children[0]);
    loop([&] {
        walk(*node.children[1]);
        merge(loops_.back().breaks, state_);
        scoped(*node.children[3]);
        // `continue` also reaches the step
        State &continues = loops_.back().continues;
        if (compilerMutation() != 262) // mutation 262: the step does not see `continue`
            merge(state_, continues);
        continues.reachable = false;
        walk(*node.children[2]);
    });
    state_.variables.resize(mark);
}

void Walker::forEachLoop(const SyntaxNode &node) {
    walk(*node.children[1]);
    bool fromChannel = program_.channelLoops.count(&node) != 0;
    Ty sequence = typeOf(*node.children[1]);
    // what a walked class hands out stays its own: it cannot be moved away (K-161)
    bool fromClass = program_.classLoops.count(&node) != 0;
    bool owned = fromChannel || !(sequence.is(TyKind::Array) && isMovableTy(sequence.element()));
    loop([&] {
        merge(loops_.back().breaks, state_);
        size_t mark = state_.variables.size();
        declare(std::string(node.text), owned && !fromClass);
        if (node.children.size() > 3)
            declare(std::string(node.children[3]->text), false);
        if (sequence.is(TyKind::Array) && isMovableTy(sequence.element())) {
            state_.variables.back().locks = derived(*node.children[1]);
            state_.variables.back().sureLocks = surely(*node.children[1]);
        }
        walk(*node.children[2]);
        state_.variables.resize(mark);
    });
}

void Walker::lambda(const SyntaxNode &node) {
    checkLockLambda(node);
    State before = state_;
    size_t base = lambdaBase_;
    lambdaBase_ = state_.variables.size();
    auto found = program_.lambdaInfos.find(&node);
    if (found != program_.lambdaInfos.end()) {
        const FunctionInfo &lambda = *found->second;
        bool outer = std::exchange(inDefer_, lambda.isDefer);
        // the value a callback gets was received from the channel: the callback owns it (K-125/4)
        for (size_t i = 0; i < lambda.parameters.size(); ++i)
            declare(lambda.parameterNames[i],
                    lambda.isCallback || !isMovableTy(lambda.parameters[i]), true);
        walk(*node.children[2]);
        inDefer_ = outer;
    }
    lambdaBase_ = base;
    state_ = before;
    for (const auto &[index, captured] : lambdaEffects_)
        if (index < state_.variables.size() && compilerMutation() != 266) { // mutation 266
            state_.variables[index].owned = false;
            state_.variables[index].captured = state_.variables[index].captured || captured;
        }
    if (base == 0)
        lambdaEffects_.clear();
}

void Walker::changedByLambda(size_t index, bool captured) {
    lambdaEffects_.push_back({index, captured});
}

void Walker::call(const SyntaxNode &node) {
    bool send = program_.sendCalls.count(&node) != 0;
    bool spawn = program_.spawns.count(&node) != 0;
    const SyntaxNode &callee = *node.children[0];
    // a method's receiver is used as a whole (`x.items.push`), a plain read of `x.items` is not
    walk(callee.kind == NodeKind::Member ? *callee.children[0] : callee);
    size_t mark = movedArguments_.size();
    for (size_t i = 1; i < node.children.size(); ++i) {
        if (send || spawn)
            transfer(*node.children[i], send ? "send" : "spawn");
        else
            walk(*node.children[i]);
        if (spawn) {
            const SyntaxNode *value = node.children[i];
            while (value->kind == NodeKind::Paren || value->kind == NodeKind::MoveArgument)
                value = value->children[0];
            int index = localOf(*value);
            if (index >= 0 && state_.variables[index].movedBy != nullptr)
                movedArguments_.push_back(index);
        }
    }
    movedArguments_.resize(mark);
    // an `out` handle is a new value of its variable, once every argument has been read
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &argument = *node.children[i];
        if (argument.kind != NodeKind::OutArgument || !isExternHandle(argument))
            continue;
        if (int index = localOf(*argument.children[0]); index >= 0) {
            state_.variables[index].movedBy = nullptr;
            state_.variables[index].frozen = state_.variables[index].frozenAlways = false;
            state_.variables[index].owned = true;
        }
    }
    auto callback = program_.callbacks.find(&node);
    if (callback == program_.callbacks.end())
        return;
    // the callback may run at any later idle point: what it captures can no longer be moved
    for (const auto &capture : callback->second.lambda->captures)
        for (size_t i = state_.variables.size(); i-- > 0;)
            if (state_.variables[i].name == capture.name) {
                state_.variables[i].owned = false;
                state_.variables[i].captured = true;
                if (i < lambdaBase_)
                    changedByLambda(i, true);
                break;
            }
}

} // namespace saqut::compiler::ownership
