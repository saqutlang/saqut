// Collecting declarations from the syntax trees (SourceIndex.h).
#include "debugger/SourceIndex.h"

#include "frontend/Diagnostic.h"
#include "frontend/Parser.h"
#include "runtime/error_kinds.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <vector>

namespace saqut::debugger {

using frontend::NodeKind;
using frontend::SyntaxNode;

// One walk over one file, with an explicit stack (trees can be deep).
class SourceWalker {
  public:
    SourceWalker(SourceIndex &index, const std::string &key, const frontend::SourceFile &file)
        : index_(index), key_(key), file_(file) {}

    void walk(const SyntaxNode &root) {
        std::vector<Step> pending{{&root, static_cast<unsigned>(file_.lineCount()), 0}};
        while (!pending.empty()) {
            Step step = pending.back();
            pending.pop_back();
            visit(step);
            if (isFunction(*step.node))
                index_.functions_.emplace(std::make_pair(key_, startLine(*step.node)),
                                          endLine(*step.node));
            unsigned scope = opensScope(*step.node) ? endLine(*step.node) : step.scopeEnd;
            unsigned function = isFunction(*step.node) ? startLine(*step.node) : step.function;
            for (const SyntaxNode *child : step.node->children)
                pending.push_back({child, scope, function});
        }
    }

  private:
    struct Step {
        const SyntaxNode *node;
        unsigned scopeEnd;
        unsigned function; // the line of the enclosing function or lambda
    };

    static bool opensScope(const SyntaxNode &node) {
        return node.kind == NodeKind::Block || node.kind == NodeKind::ForStatement ||
               node.kind == NodeKind::ForEachStatement || node.kind == NodeKind::ForExpression ||
               node.kind == NodeKind::ForEachExpression;
    }
    static bool isFunction(const SyntaxNode &node) {
        return node.kind == NodeKind::Function || node.kind == NodeKind::Method ||
               node.kind == NodeKind::Lambda || node.kind == NodeKind::Defer;
    }
    unsigned startLine(const SyntaxNode &node) const {
        return static_cast<unsigned>(file_.lineColumn(node.span.begin).line);
    }
    unsigned endLine(const SyntaxNode &node) const {
        return static_cast<unsigned>(file_.lineColumn(node.span.end).line);
    }
    std::string textOf(const SyntaxNode &node) const {
        if (node.kind == NodeKind::Missing || node.span.end <= node.span.begin)
            return {};
        return std::string(file_.text().substr(node.span.begin, node.span.length()));
    }

    void declare(const SyntaxNode &node, unsigned line, const Step &step, Declaration declaration) {
        declaration.type = node.children.empty() ? "" : textOf(*node.children[0]);
        index_.variables_[{key_, line, std::string(node.text)}] = std::move(declaration);
        (void)step;
    }

    void visit(const Step &step) {
        const SyntaxNode &node = *step.node;
        switch (node.kind) {
        case NodeKind::Declarator:
            declare(node, startLine(node), step,
                    {"", step.scopeEnd, false, node.children.size() > 1});
            break;
        case NodeKind::Parameter: // DWARF gives parameters the function's line
            declare(node, step.function, step, {"", step.scopeEnd, true, true});
            break;
        case NodeKind::ForEachStatement:
        case NodeKind::ForEachExpression:
        case NodeKind::ForEachValue:
            declare(node, startLine(node), step,
                    {"", node.kind == NodeKind::ForEachValue ? step.scopeEnd : endLine(node), false,
                     true});
            break;
        case NodeKind::Struct:
        case NodeKind::Class:
            aggregate(node);
            break;
        case NodeKind::Enum:
            enumeration(node);
            break;
        case NodeKind::MoveArgument:
            moved(node.children.empty() ? nullptr : node.children[0]);
            break;
        case NodeKind::Call:
            if (!node.children.empty() && node.children[0]->kind == NodeKind::Member &&
                node.children[0]->text == "send")
                for (size_t i = 1; i < node.children.size(); ++i)
                    moved(node.children[i]);
            break;
        case NodeKind::SpawnStatement:
            if (!node.children.empty())
                for (size_t i = 1; i < node.children[0]->children.size(); ++i)
                    moved(node.children[0]->children[i]);
            break;
        default:
            break;
        }
    }

    void moved(const SyntaxNode *value) {
        if (value != nullptr && value->kind == NodeKind::Name)
            index_.moves_.emplace(std::make_pair(key_, std::string(value->text)),
                                  startLine(*value));
    }

    void aggregate(const SyntaxNode &node) {
        SourceIndex::Aggregate &result = index_.aggregates_[std::string(node.text)];
        std::vector<const SyntaxNode *> members(node.children.begin(), node.children.end());
        while (!members.empty()) {
            const SyntaxNode *member = members.back();
            members.pop_back();
            if (member->kind == NodeKind::Field && !member->children.empty())
                result.fields[std::string(member->text)] = textOf(*member->children[0]);
            else if (member->kind == NodeKind::ClassBase && !member->children.empty())
                result.base = textOf(*member->children[0]);
            else if (member->kind == NodeKind::TypeParameters)
                for (const SyntaxNode *parameter : member->children)
                    result.parameters.insert(std::string(parameter->text));
            else if (member->kind == NodeKind::MemberGroup)
                members.insert(members.end(), member->children.begin(), member->children.end());
        }
    }

    void enumeration(const SyntaxNode &node) {
        auto &values = index_.enums_[std::string(node.text)];
        int64_t next = 0;
        for (const SyntaxNode *member : node.children) {
            if (member->hasValue)
                next = static_cast<int64_t>(member->integerValue);
            values.emplace(next++, std::string(member->text));
        }
    }

    SourceIndex &index_;
    const std::string &key_;
    const frontend::SourceFile &file_;
};

SourceIndex::SourceIndex() {
    // mutation 1173: the `type` of an Error shows as a number
    if (compilerMutation() == 1173)
        return;
    int64_t next = 0;
#define SAQUT_ERROR_KIND_NAME(name) enums_["ErrorType"].emplace(next++, #name);
    SAQUT_ERROR_KINDS(SAQUT_ERROR_KIND_NAME)
#undef SAQUT_ERROR_KIND_NAME
    aggregates_["Error"].fields["type"] = "ErrorType";
}

void SourceIndex::load(const std::string &key, const std::string &path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream)
        return;
    std::stringstream text;
    text << stream.rdbuf();
    frontend::DiagnosticSink sink;
    frontend::SourceFile file = frontend::SourceFile::load(path, text.str(), sink);
    frontend::SyntaxTree tree = frontend::parseSourceUnit(file, sink);
    if (tree.root != nullptr)
        SourceWalker(*this, key, file).walk(*tree.root);
}

const Declaration *SourceIndex::variable(const std::string &key, unsigned line,
                                         const std::string &name) const {
    auto found = variables_.find({key, line, name});
    return found == variables_.end() ? nullptr : &found->second;
}

bool SourceIndex::movedBetween(const std::string &key, const std::string &name, unsigned first,
                               unsigned last) const {
    auto [begin, end] = moves_.equal_range({key, name});
    return std::any_of(
        begin, end, [&](const auto &move) { return move.second >= first && move.second <= last; });
}

unsigned SourceIndex::functionLine(const std::string &key, unsigned first, unsigned last) const {
    unsigned result = 0;
    for (const auto &[start, end] : functions_)
        if (start.first == key && start.second <= first && end >= last)
            result = std::max(result, start.second);
    return result;
}

std::string SourceIndex::fieldType(const std::string &type, const std::string &field) const {
    std::string name = type.substr(0, type.find('<'));
    for (int depth = 0; depth < 64; ++depth) {
        auto found = aggregates_.find(name);
        if (found == aggregates_.end())
            break;
        auto member = found->second.fields.find(field);
        if (member != found->second.fields.end()) {
            const std::string &written = member->second;
            bool generic =
                found->second.parameters.count(written.substr(0, written.find_first_of("<[")));
            return generic ? std::string() : written;
        }
        name = found->second.base.substr(0, found->second.base.find('<'));
    }
    return {};
}

std::optional<std::string> SourceIndex::enumMember(const std::string &type, int64_t value) const {
    auto found = enums_.find(type);
    if (found == enums_.end())
        return std::nullopt;
    auto member = found->second.find(value);
    if (member == found->second.end())
        return std::nullopt;
    return type + "." + member->second;
}

} // namespace saqut::debugger
