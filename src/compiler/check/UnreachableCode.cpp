// Statements after one that control never leaves: `return`, `break`, `continue`, a `yield` that
// ends its block, an `if` whose two branches do one of these, and a loop with the condition `true`
// and no `break`. Only the first statement of a dead tail is reported.
#include "compiler/check/DeadCode.h"
#include "support/CompilerMutation.h"

#include <vector>

namespace saqut::compiler {

namespace {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

class UnreachableWalk {
  public:
    explicit UnreachableWalk(TypedProgram &program) : program_(program) {}

    // Walks everything below `node`; true when control never gets past it.
    bool walk(const SyntaxNode &node) {
        switch (node.kind) {
        case NodeKind::Block:
            return block(node);
        case NodeKind::Return:
        case NodeKind::Break:
        case NodeKind::Continue:
            children(node);
            if (node.kind == NodeKind::Break && !breaks_.empty())
                breaks_.back() = true;
            return true;
        case NodeKind::Yield:
            children(node);
            // mutation 1268: in a loop value `yield` ends the path as well
            return collecting_.empty() || !collecting_.back() || compilerMutation() == 1268;
        case NodeKind::IfStatement:
            return branches(node);
        case NodeKind::LockStatement: {
            bool ends = false;
            for (const SyntaxNode *child : node.children)
                ends = walk(*child);
            return ends;
        }
        case NodeKind::WhileStatement:
        case NodeKind::ForStatement:
            return loop(node, false);
        case NodeKind::ForEachStatement:
            loop(node, false);
            return false;
        case NodeKind::WhileExpression:
        case NodeKind::ForExpression:
        case NodeKind::ForEachExpression:
            loop(node, true);
            return false;
        case NodeKind::IfExpression:
        case NodeKind::SwitchExpression:
        case NodeKind::Catch:
        case NodeKind::Else:
            value(node);
            return false;
        case NodeKind::Function:
        case NodeKind::Method:
        case NodeKind::Lambda:
            function(node);
            return false;
        default:
            children(node);
            return false;
        }
    }

  private:
    void children(const SyntaxNode &node) {
        for (const SyntaxNode *child : node.children)
            walk(*child);
    }

    // A block in here that `yield`s gives the value and ends.
    void value(const SyntaxNode &node) {
        collecting_.push_back(false);
        children(node);
        collecting_.pop_back();
    }

    void function(const SyntaxNode &node) {
        const SyntaxNode &result = *node.children[0];
        bool isVoid = result.kind == NodeKind::Missing || result.text == "void";
        returnsValue_.push_back(!isVoid);
        value(node);
        returnsValue_.pop_back();
    }

    bool branches(const SyntaxNode &node) {
        walk(*node.children[0]);
        bool first = walk(*node.children[1]);
        bool second = node.children.size() > 2 && walk(*node.children[2]);
        return first && second;
    }

    bool isForever(const SyntaxNode &node) const {
        const SyntaxNode *condition =
            node.kind == NodeKind::WhileStatement ? node.children[0] : node.children[1];
        if (node.kind == NodeKind::ForStatement && condition->kind == NodeKind::Missing)
            return true;
        while (condition->kind == NodeKind::Paren)
            condition = condition->children[0];
        return condition->kind == NodeKind::Bool && condition->text == "true";
    }

    bool loop(const SyntaxNode &node, bool isValue) {
        if (isValue)
            collecting_.push_back(true);
        breaks_.push_back(false);
        children(node);
        bool left = breaks_.back();
        breaks_.pop_back();
        if (isValue)
            collecting_.pop_back();
        bool counted = node.kind == NodeKind::WhileStatement || node.kind == NodeKind::ForStatement;
        // mutation 1267: a loop with a `break` never ends either
        return counted && isForever(node) && (!left || compilerMutation() == 1267) &&
               compilerMutation() != 1266; // mutation 1266: an endless loop is not seen
    }

    bool block(const SyntaxNode &node) {
        const SyntaxNode *ended = nullptr;
        for (size_t i = 0; i < node.children.size(); ++i) {
            const SyntaxNode &statement = *node.children[i];
            if (ended != nullptr && statement.kind != NodeKind::EmptyStatement) {
                report(*ended, statement, node, i);
                return true;
            }
            if (walk(statement))
                ended = &statement;
        }
        return ended != nullptr;
    }

    void report(const SyntaxNode &ended, const SyntaxNode &first, const SyntaxNode &block,
                size_t at) {
        // The type checker wants a `return` after an endless loop of a function that is not void.
        bool endless =
            ended.kind == NodeKind::WhileStatement || ended.kind == NodeKind::ForStatement;
        if (endless && first.kind == NodeKind::Return && !returnsValue_.empty() &&
            returnsValue_.back() && at + 1 == block.children.size())
            return;
        frontend::SourceSpan span = first.span;
        span.end = block.children.back()->span.end;
        program_.warnings.push_back({frontend::Severity::Warning, DiagnosticCode::UnreachableCode,
                                     span, "this code is never reached", "remove it"});
    }

    TypedProgram &program_;
    std::vector<bool> breaks_;       // per loop around: it has a `break`
    std::vector<bool> returnsValue_; // per function around: its return type is not `void`
    std::vector<bool> collecting_;   // per value around: it is a loop, so `yield` goes on
};

} // namespace

void warnUnreachableCode(TypedProgram &program, const SyntaxNode &unit) {
    UnreachableWalk(program).walk(unit);
}

} // namespace saqut::compiler
