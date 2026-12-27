// `let` and `const` of a function body that no expression reads. Parameters, loop variables and
// `catch e` are only declared here so that they hide outer names. A plain `x = v` or `x += v` is
// not a read; everything else that names the variable is, a lambda included.
#include "compiler/check/DeadCode.h"
#include "support/CompilerMutation.h"

#include <string_view>
#include <unordered_map>
#include <vector>

namespace saqut::compiler {

namespace {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

struct Local {
    const SyntaxNode *declarator = nullptr; // null: a name that is never reported
    bool read = false;
};

class UnusedWalk {
  public:
    explicit UnusedWalk(TypedProgram &program) : program_(program) {}

    void walk(const SyntaxNode &node) {
        switch (node.kind) {
        case NodeKind::Block:
        case NodeKind::ForStatement:
        case NodeKind::ForExpression:
        case NodeKind::Function:
        case NodeKind::Method:
            scoped(node);
            break;
        case NodeKind::Lambda:
            lambda(node);
            break;
        case NodeKind::Catch:
            caught(node);
            break;
        case NodeKind::ForEachStatement:
        case NodeKind::ForEachExpression:
            forEach(node);
            break;
        case NodeKind::Let:
        case NodeKind::Const:
            declaration(node);
            break;
        case NodeKind::Parameter:
            declare(node.text, nullptr);
            break;
        case NodeKind::Assignment:
            assignment(node);
            break;
        case NodeKind::Name:
            read(node.text);
            break;
        default:
            children(node);
        }
    }

  private:
    void children(const SyntaxNode &node) {
        for (const SyntaxNode *child : node.children)
            walk(*child);
    }

    void scoped(const SyntaxNode &node) {
        scopes_.emplace_back();
        children(node);
        close();
    }

    void lambda(const SyntaxNode &node) {
        // mutation 1262: what a lambda reads is not seen
        if (compilerMutation() != 1262)
            scoped(node);
    }

    void caught(const SyntaxNode &node) {
        walk(*node.children[0]);
        scopes_.emplace_back();
        if (!node.text.empty())
            declare(node.text, nullptr);
        walk(*node.children[1]);
        close();
    }

    void forEach(const SyntaxNode &node) {
        walk(*node.children[1]);
        scopes_.emplace_back();
        declare(node.text, nullptr);
        if (node.children.size() > 3)
            declare(node.children[3]->text, nullptr);
        walk(*node.children[2]);
        close();
    }

    void declaration(const SyntaxNode &node) {
        bool local = !scopes_.empty(); // a module-level value is not looked at
        for (const SyntaxNode *declarator : node.children) {
            for (size_t i = 1; i < declarator->children.size(); ++i)
                walk(*declarator->children[i]); // the value is read before the name exists
            if (local)
                declare(declarator->text, declarator);
        }
    }

    void assignment(const SyntaxNode &node) {
        const SyntaxNode &target = *node.children[0];
        // mutation 1261: being written counts as being read
        if (target.kind != NodeKind::Name || compilerMutation() == 1261)
            walk(target);
        walk(*node.children[1]);
    }

    void declare(std::string_view name, const SyntaxNode *declarator) {
        if (!scopes_.empty())
            scopes_.back()[name].push_back({declarator, false});
    }

    void read(std::string_view name) {
        for (size_t i = scopes_.size(); i-- > 0;) {
            auto found = scopes_[i].find(name);
            if (found != scopes_[i].end()) {
                found->second.back().read = true;
                return;
            }
        }
    }

    void close() {
        for (const auto &[name, declarations] : scopes_.back())
            for (const Local &local : declarations)
                report(name, local);
        scopes_.pop_back();
    }

    void report(std::string_view name, const Local &local) {
        // mutation 1263: a name starting with `_` is reported too
        if (local.read || local.declarator == nullptr || name.empty() ||
            (name.starts_with('_') && compilerMutation() != 1263))
            return;
        auto type = program_.types.find(local.declarator);
        if (type == program_.types.end() || !isInertType(type->second))
            return;
        frontend::SourceSpan span = local.declarator->span;
        span.end = span.begin + name.size();
        program_.warnings.push_back({frontend::Severity::Warning, DiagnosticCode::UnusedVariable,
                                     span, "`" + std::string(name) + "` is never read",
                                     "remove it, or start its name with `_` to keep it"});
    }

    TypedProgram &program_;
    // name -> the declarations of one scope, the visible one last
    std::vector<std::unordered_map<std::string_view, std::vector<Local>>> scopes_;
};

} // namespace

void warnUnusedLocals(TypedProgram &program, const SyntaxNode &unit) {
    UnusedWalk(program).walk(unit);
}

} // namespace saqut::compiler
