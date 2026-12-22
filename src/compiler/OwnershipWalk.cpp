// The walk of one function body: branches, loops, lambdas and the statements that change the state
// (DECISIONS.md K-120/18).
#include "compiler/OwnershipWalker.h"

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

void Walker::walk(const SyntaxNode &node) {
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
    case NodeKind::Declarator:
        declaratorNode(node);
        return;
    case NodeKind::Assignment:
        assignment(node);
        return;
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
    case NodeKind::ForExpression:
        forLoop(node);
        return;
    case NodeKind::ForEachStatement:
    case NodeKind::ForEachExpression:
        forEachLoop(node);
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
        if (node.kind == NodeKind::Yield)
            return;
        state_.reachable = false;
        return;
    case NodeKind::Lambda:
        lambda(node);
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
    int lock = node.children.size() > 1 ? derived(*node.children[1]) : 0;
    declare(std::string(node.text), owned);
    state_.variables.back().lock = lock;
}

void Walker::assignment(const SyntaxNode &node) {
    const SyntaxNode &target = *node.children[0];
    walk(*node.children[1]);
    checkLockStore(node);
    checkFrozenWrite(target);
    int index = localOf(target);
    if (index >= 0 && node.text == "=") {
        state_.variables[index].movedBy = nullptr;
        state_.variables[index].frozen = state_.variables[index].frozenAlways = false;
        state_.variables[index].frozenBy.clear();
        state_.variables[index].owned = !isMovableTy(typeOf(target)) || isOwned(*node.children[1]);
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
        walk(*node.children[2]);
    });
    state_.variables.resize(mark);
}

void Walker::forEachLoop(const SyntaxNode &node) {
    walk(*node.children[1]);
    bool fromChannel = program_.channelLoops.count(&node) != 0;
    Ty sequence = typeOf(*node.children[1]);
    bool owned = fromChannel || !(sequence.is(TyKind::Array) && isMovableTy(sequence.element()));
    loop([&] {
        merge(loops_.back().breaks, state_);
        size_t mark = state_.variables.size();
        declare(std::string(node.text), owned);
        if (sequence.is(TyKind::Array) && isMovableTy(sequence.element()))
            state_.variables.back().lock = derived(*node.children[1]);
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
        // the value a callback gets was received from the channel: the callback owns it (K-125/4)
        for (size_t i = 0; i < lambda.parameters.size(); ++i)
            declare(lambda.parameterNames[i],
                    lambda.isCallback || !isMovableTy(lambda.parameters[i]), true);
        walk(*node.children[2]);
    }
    lambdaBase_ = base;
    state_ = before;
}

void Walker::call(const SyntaxNode &node) {
    bool send = program_.sendCalls.count(&node) != 0;
    bool spawn = program_.spawns.count(&node) != 0;
    const SyntaxNode &callee = *node.children[0];
    // a method's receiver is used as a whole (`x.items.push`), a plain read of `x.items` is not
    walk(callee.kind == NodeKind::Member ? *callee.children[0] : callee);
    for (size_t i = 1; i < node.children.size(); ++i) {
        if (send || spawn)
            transfer(*node.children[i], send ? "send" : "spawn");
        else
            walk(*node.children[i]);
    }
    auto callback = program_.callbacks.find(&node);
    if (callback == program_.callbacks.end())
        return;
    // the callback may run at any later idle point: what it captures can no longer be moved
    for (const auto &capture : callback->second.lambda->captures)
        for (size_t i = state_.variables.size(); i-- > 0;)
            if (state_.variables[i].name == capture.name) {
                state_.variables[i].owned = false;
                break;
            }
}

} // namespace saqut::compiler::ownership
