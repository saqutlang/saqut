// The outline of one file: top-level declarations, members of a type as children.
#include "language/Analysis.h"
#include "language/Index.h"
#include "language/Signature.h"

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

SymbolKind kindOf(const SyntaxNode &node) {
    switch (node.kind) {
    case NodeKind::Function:
        return SymbolKind::Function;
    case NodeKind::Method:
        return !node.children.empty() && node.children[0]->kind == NodeKind::Missing
                   ? SymbolKind::Constructor
                   : SymbolKind::Method;
    case NodeKind::Struct:
    case NodeKind::ExternHandle:
        return SymbolKind::Struct;
    case NodeKind::Class:
        return SymbolKind::Class;
    case NodeKind::Interface:
        return SymbolKind::Interface;
    case NodeKind::Enum:
        return SymbolKind::Enum;
    case NodeKind::EnumMember:
        return SymbolKind::EnumMember;
    case NodeKind::Field:
        return SymbolKind::Field;
    default:
        return SymbolKind::Variable;
    }
}

class Outline {
  public:
    explicit Outline(const compiler::CheckedProgram &checked)
        : checked_(checked), writer_(checked) {}

    void add(const SyntaxNode &node, std::vector<Symbol> &into) {
        switch (node.kind) {
        case NodeKind::Function:
        case NodeKind::Method:
        case NodeKind::Struct:
        case NodeKind::ExternHandle:
        case NodeKind::Class:
        case NodeKind::Interface:
        case NodeKind::Enum:
        case NodeKind::EnumMember:
        case NodeKind::Field:
            entry(node, kindOf(node), into);
            return;
        case NodeKind::Const:
        case NodeKind::Let:
            for (const SyntaxNode *declarator : node.children)
                entry(*declarator,
                      node.kind == NodeKind::Const ? SymbolKind::Constant : SymbolKind::Variable,
                      into);
            return;
        case NodeKind::MemberGroup:
        case NodeKind::ExternBlock: // the library names give no entry, the functions do
            for (const SyntaxNode *child : node.children)
                add(*child, into);
            return;
        default:
            return;
        }
    }

  private:
    void entry(const SyntaxNode &node, SymbolKind kind, std::vector<Symbol> &into) {
        Symbol symbol;
        if (isHiddenName(node.text) || !nameSpanOf(checked_, node, symbol.nameSpan))
            return;
        symbol.name = std::string(node.text);
        symbol.detail = writer_.signature(node);
        symbol.kind = kind;
        symbol.span = node.span;
        if (kind == SymbolKind::Struct || kind == SymbolKind::Class ||
            kind == SymbolKind::Interface || kind == SymbolKind::Enum)
            for (const SyntaxNode *child : node.children)
                add(*child, symbol.children);
        into.push_back(std::move(symbol));
    }

    const compiler::CheckedProgram &checked_;
    SignatureWriter writer_;
};

} // namespace

std::vector<Symbol> Analysis::symbols(const frontend::SourceFile &file) const {
    std::vector<Symbol> result;
    const auto &modules = checked_.sources().modules;
    if (file.id() >= modules.size())
        return result;
    QueryTypes types(checked_);
    Outline outline(checked_);
    for (const SyntaxNode *item : modules[file.id()].unit->children)
        outline.add(*item, result);
    return result;
}

} // namespace saqut::language
