// The backward walk behind K-121/14: a local that no path reads after the send does not count as a
// holder of the moved value. Too many live names only keeps the panic, never hides a use.
#include "compiler/Liveness.h"

#include "support/CompilerMutation.h"
#include <optional>

#include <string>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

namespace {

using frontend::NodeKind;
using frontend::SyntaxNode;
using Names = std::unordered_set<std::string>;

struct Targets {
    Names afterBreak, afterContinue;
};

class Liveness {
  public:
    explicit Liveness(TypedProgram &program) : program_(program) {}

    // What a `defer` reads is read at the end of its block, after every send written below it: it
    // stays live everywhere (too many live names only keeps the run-time check, DECISIONS.md
    // K-189).
    void collectDeferred(const SyntaxNode &node) {
        if (node.kind == NodeKind::Defer && compilerMutation() != 1342) { // mutation 1342
            Names before = std::move(live_);
            live_.clear();
            mentioned(node);
            deferred_.insert(live_.begin(), live_.end());
            live_ = std::move(before);
            return;
        }
        for (const SyntaxNode *child : node.children)
            if (child != nullptr)
                collectDeferred(*child);
    }

    void walk(const SyntaxNode &node) {
        switch (node.kind) {
        case NodeKind::Name:
            live_.insert(std::string(node.text));
            return;
        case NodeKind::LockStatement:
            scoped({std::string(node.text)}, [&] { walk(*node.children[1]); });
            walk(*node.children[0]);
            return;
        case NodeKind::Declarator:
            live_.erase(std::string(node.text));
            children(node);
            return;
        case NodeKind::Assignment:
            assignment(node);
            return;
        case NodeKind::Block:
            scoped(declaredIn(node), [&] { children(node); });
            return;
        case NodeKind::IfStatement:
        case NodeKind::SwitchStatement:
            branches(node);
            return;
        case NodeKind::IfExpression:
        case NodeKind::SwitchExpression:
            value(&live_, [&] { branches(node); });
            return;
        case NodeKind::WhileStatement:
        case NodeKind::ForStatement:
        case NodeKind::ForEachStatement:
            loopStatement(node);
            return;
        case NodeKind::WhileExpression:
        case NodeKind::ForExpression:
        case NodeKind::ForEachExpression:
            value(nullptr, [&] { loopStatement(node); });
            return;
        case NodeKind::Yield: // outside a loop it goes on after the value expression
            if (!values_.empty() && values_.back() && compilerMutation() != 271) // mutation 271
                live_ = *values_.back();
            children(node);
            return;
        case NodeKind::Break:
        case NodeKind::Continue:
            if (!targets_.empty())
                live_ = node.kind == NodeKind::Break ? targets_.back().afterBreak
                                                     : targets_.back().afterContinue;
            return;
        case NodeKind::Else:
        case NodeKind::Catch:
            value(&live_, [&] { skippable(node); });
            return;
        case NodeKind::Return:
            live_.clear();
            children(node);
            return;
        case NodeKind::Defer:
        case NodeKind::Lambda: // it may run at any point of the call it is written in
            mentioned(node);
            return;
        case NodeKind::New: // `mutex<T>(v)` sends its value
        case NodeKind::Call:
            if (program_.sendCalls.count(&node) != 0 || program_.spawns.count(&node) != 0) {
                program_.liveAfter[&node].insert(live_.begin(), live_.end());
                program_.liveAfter[&node].insert(deferred_.begin(), deferred_.end());
            }
            children(node);
            return;
        default:
            children(node);
            return;
        }
    }

  private:
    // `after`: the names live behind a value expression, null for a loop (its `yield` goes on).
    template <typename Body> void value(const Names *after, Body body) {
        values_.push_back(after == nullptr ? std::nullopt : std::optional<Names>(*after));
        body();
        values_.pop_back();
    }

    void loopStatement(const SyntaxNode &node) {
        if (node.kind == NodeKind::ForStatement || node.kind == NodeKind::ForExpression)
            scoped(declaredIn(*node.children[0]), [&] {
                loop(node.children[1], node.children[3], node.children[2]);
                walk(*node.children[0]);
            });
        else if (node.kind == NodeKind::ForEachStatement ||
                 node.kind == NodeKind::ForEachExpression) {
            std::vector<std::string> names{std::string(node.text)};
            if (node.children.size() > 3)
                names.emplace_back(node.children[3]->text);
            scoped(names, [&] { loop(nullptr, node.children[2], nullptr); });
            walk(*node.children[1]);
        } else {
            loop(node.children[0], node.children[1], nullptr);
        }
    }

    void children(const SyntaxNode &node) {
        for (size_t i = node.children.size(); i-- > 0;)
            if (node.children[i] != nullptr)
                walk(*node.children[i]);
    }

    void mentioned(const SyntaxNode &node) {
        if (node.kind == NodeKind::Name)
            live_.insert(std::string(node.text));
        for (const SyntaxNode *child : node.children)
            if (child != nullptr)
                mentioned(*child);
    }

    static std::vector<std::string> declaredIn(const SyntaxNode &node) {
        std::vector<std::string> names;
        auto add = [&](const SyntaxNode &statement) {
            if (statement.kind == NodeKind::Let || statement.kind == NodeKind::Const)
                for (const SyntaxNode *declarator : statement.children)
                    names.emplace_back(declarator->text);
        };
        add(node);
        if (node.kind == NodeKind::Block)
            for (const SyntaxNode *statement : node.children)
                add(*statement);
        return names;
    }

    // The names `declared` inside `body` are other variables than the outer ones of the same name.
    template <typename Body> void scoped(const std::vector<std::string> &declared, Body body) {
        std::vector<std::string> outer;
        for (const std::string &name : declared)
            if (live_.erase(name) != 0)
                outer.push_back(name);
        body();
        for (const std::string &name : declared)
            live_.erase(name);
        live_.insert(outer.begin(), outer.end());
    }

    void assignment(const SyntaxNode &node) {
        const SyntaxNode &target = *node.children[0];
        if (target.kind == NodeKind::Name && node.text == "=")
            live_.erase(std::string(target.text));
        else
            walk(target);
        walk(*node.children[1]);
    }

    // `x else { }` / `x catch (e) { }`: the block runs on one path only, so a `return` in it does
    // not end what is live after the whole expression.
    void skippable(const SyntaxNode &node) {
        const Names after = live_;
        for (size_t i = node.children.size(); i-- > 1;)
            if (node.children[i] != nullptr)
                walk(*node.children[i]);
        live_.insert(after.begin(), after.end());
        walk(*node.children[0]);
    }

    // `if` / `switch`: each branch starts from what is live after the statement. Without an `else`
    // or `default` the statement can also be skipped, which the union with `after` covers.
    void branches(const SyntaxNode &node) {
        Names after = live_, joined = live_;
        for (size_t i = 1; i < node.children.size(); ++i) {
            live_ = after;
            walk(*node.children[i]);
            joined.insert(live_.begin(), live_.end());
        }
        live_ = joined;
        walk(*node.children[0]);
    }

    // condition, body, step, back to the condition: repeated until the set at the condition stops
    // growing. `condition` and `step` may be null.
    void loop(const SyntaxNode *condition, const SyntaxNode *body, const SyntaxNode *step) {
        const Names after = live_;
        Names head = after;
        for (;;) {
            live_ = head;
            if (step != nullptr)
                walk(*step);
            targets_.push_back({after, live_});
            walk(*body);
            targets_.pop_back();
            live_.insert(after.begin(), after.end());
            if (condition != nullptr)
                walk(*condition);
            size_t before = head.size();
            head.insert(live_.begin(), live_.end());
            if (head.size() == before)
                break;
        }
        live_ = head;
    }

    TypedProgram &program_;
    Names live_, deferred_;
    std::vector<Targets> targets_;
    std::vector<std::optional<Names>> values_; // per open value expression
};

} // namespace

void recordLiveness(TypedProgram &program, const SyntaxNode &body) {
    Liveness liveness(program);
    liveness.collectDeferred(body);
    liveness.walk(body);
}

} // namespace saqut::compiler
