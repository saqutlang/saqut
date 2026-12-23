// See ModuleExports.h.
#include "driver/ModuleExports.h"

#include "driver/StandardLibrary.h"
#include "frontend/DeclarationText.h"
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

#include <unordered_set>

namespace saqut::driver {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

struct Collector {
    const frontend::SourceFile &file;
    std::vector<ModuleName> names;
    std::unordered_set<std::string> seen;

    void add(const SyntaxNode &node, NameKind kind, bool exported, std::string signature,
             const SyntaxNode &documented) {
        std::string name(node.text);
        if (name.empty() || name.starts_with("__") || !seen.insert(name).second)
            return;
        names.push_back({std::move(name), kind, exported, std::move(signature),
                         frontend::commentAbove(file, documented)});
    }

    void item(const SyntaxNode &node) {
        auto header = [&] { return frontend::declarationHeader(file, node); };
        switch (node.kind) {
        case NodeKind::Function:
            add(node, NameKind::Function, node.exported, header(), node);
            break;
        case NodeKind::Struct:
            add(node, NameKind::Struct, node.exported, header(), node);
            break;
        case NodeKind::Class:
            add(node, NameKind::Class, node.exported, header(), node);
            break;
        case NodeKind::Interface:
            add(node, NameKind::Interface, node.exported, header(), node);
            break;
        case NodeKind::Enum:
            add(node, NameKind::Enum, node.exported, header(), node);
            break;
        case NodeKind::Let:
        case NodeKind::Const:
            for (const SyntaxNode *declarator : node.children)
                variable(node, *declarator);
            break;
        default:
            break;
        }
    }

    void variable(const SyntaxNode &keyword, const SyntaxNode &declarator) {
        bool constant = keyword.kind == NodeKind::Const;
        std::string signature =
            std::string(constant ? "const " : "let ") + std::string(declarator.text);
        if (!declarator.children.empty() && declarator.children[0]->kind != NodeKind::Missing) {
            const frontend::SourceSpan &type = declarator.children[0]->span;
            signature += " : " + frontend::oneLineSource(file, type.begin, type.end);
        }
        add(declarator, constant ? NameKind::Constant : NameKind::Variable, keyword.exported,
            std::move(signature), declarator);
    }
};

// A std function whose first parameter is `self` or `type` is a member, written `value.name()`.
bool isStandardMember(const SyntaxNode &node) {
    if (node.kind != NodeKind::Function)
        return false;
    for (const SyntaxNode *child : node.children)
        if (child->kind == NodeKind::ParameterList && !child->children.empty()) {
            std::string_view first = child->children.front()->text;
            return first == "self" || first == "type";
        }
    return false;
}

StandardModule readStandard(const StandardSource &source) {
    frontend::DiagnosticSink sink;
    frontend::SourceFile file(standardFileName(source.name), source.text);
    frontend::SyntaxTree tree = frontend::parseSourceUnit(file, sink);
    Collector collector{file, {}, {}};
    for (const SyntaxNode *item : tree.root->children)
        if ((item->exported && !isStandardMember(*item)) ||
            compilerMutation() == 530) // mutation 530: std members and privates are offered
            collector.item(*item);
    return {source.name, std::move(collector.names)};
}

} // namespace

std::vector<ModuleName> moduleNames(const frontend::SourceFile &file, const SyntaxNode &unit) {
    Collector collector{file, {}, {}};
    for (const SyntaxNode *item : unit.children)
        collector.item(*item);
    return std::move(collector.names);
}

std::vector<ModuleName> parseModuleNames(const std::string &fileName, std::string_view text) {
    frontend::DiagnosticSink sink;
    frontend::SourceFile file = frontend::SourceFile::load(fileName, text, sink);
    frontend::SyntaxTree tree = frontend::parseSourceUnit(file, sink);
    return moduleNames(file, *tree.root);
}

const std::vector<StandardModule> &standardModules() {
    static const std::vector<StandardModule> modules = [] {
        std::vector<StandardModule> result;
        for (const StandardSource &source : standardSources()) {
            StandardModule module = readStandard(source);
            if (!module.names.empty())
                result.push_back(std::move(module));
        }
        return result;
    }();
    return modules;
}

} // namespace saqut::driver
