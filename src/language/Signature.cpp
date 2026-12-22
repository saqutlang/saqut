// Headers are cut out of the source (they read as the author wrote them); variables are composed
// from the checked type, which they need not write.
#include "language/Signature.h"

#include "compiler/ProgramInfo.h"

#include <algorithm>

namespace saqut::language {

using compiler::Ty;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// Source text on one line: runs of white space become one blank, trailing `{` and `;` go.
std::string oneLine(std::string_view text) {
    std::string result;
    bool space = false;
    for (char c : text) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            space = !result.empty();
            continue;
        }
        if (space)
            result += ' ';
        space = false;
        result += c;
    }
    while (!result.empty() && (result.back() == '{' || result.back() == ' ' ||
                               result.back() == ';' || result.back() == ','))
        result.pop_back();
    if (result.rfind("export ", 0) == 0)
        result.erase(0, 7);
    return result;
}

std::string_view trimmed(std::string_view line) {
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
        line.remove_prefix(1);
    return line;
}

} // namespace

SignatureWriter::SignatureWriter(const compiler::CheckedProgram &checked) : checked_(checked) {
    for (const auto &module : checked.sources().modules)
        collect(*module.unit, {});
}

void SignatureWriter::collect(const SyntaxNode &node, const Context &context) {
    contexts_[&node] = context;
    Context inner = context;
    if (node.kind == NodeKind::Let || node.kind == NodeKind::Const)
        inner.keyword = &node;
    if (node.kind == NodeKind::Struct || node.kind == NodeKind::Class ||
        node.kind == NodeKind::Interface || node.kind == NodeKind::Enum)
        inner.parent = &node;
    for (const SyntaxNode *child : node.children)
        collect(*child, inner);
}

std::string SignatureWriter::slice(const SyntaxNode &node, size_t end) const {
    const frontend::SourceFile *file = checked_.sources().fileById(node.span.file);
    if (file == nullptr || end < node.span.begin)
        return {};
    return oneLine(file->text().substr(node.span.begin, end - node.span.begin));
}

Ty SignatureWriter::typeOf(const SyntaxNode &declaration) const {
    const compiler::TypedProgram &program = checked_.program();
    auto declared = program.record.declaredTypes.find(&declaration);
    if (declared != program.record.declaredTypes.end())
        return declared->second;
    auto found = program.types.find(&declaration);
    return found == program.types.end() ? Ty::Error : found->second;
}

std::string SignatureWriter::variable(const SyntaxNode &declaration) const {
    std::string name(declaration.text);
    auto context = contexts_.find(&declaration);
    const SyntaxNode *keyword = context == contexts_.end() ? nullptr : context->second.keyword;
    std::string prefix;
    if (keyword != nullptr)
        prefix = keyword->kind == NodeKind::Const ? "const " : "let ";
    else if (declaration.kind == NodeKind::ForEachStatement ||
             declaration.kind == NodeKind::ForEachExpression)
        prefix = declaration.isConst ? "const " : "let ";
    Ty type = typeOf(declaration);
    if (type != Ty::Error)
        return prefix + name + " : " + compiler::tyName(type);
    // unknown (a broken place): what the source says
    if (declaration.kind == NodeKind::Declarator && !declaration.children.empty() &&
        declaration.children[0]->kind != NodeKind::Missing)
        return prefix + slice(declaration, declaration.children[0]->span.end);
    return prefix + name;
}

// `Type.member` for fields and enum members.
std::string SignatureWriter::member(const SyntaxNode &declaration) const {
    auto context = contexts_.find(&declaration);
    std::string owner;
    if (context != contexts_.end() && context->second.parent != nullptr)
        owner = std::string(context->second.parent->text) + ".";
    if (declaration.kind == NodeKind::EnumMember) {
        int64_t value = 0;
        if (context != contexts_.end() && context->second.parent != nullptr)
            for (const SyntaxNode *item : context->second.parent->children) {
                if (item->hasValue)
                    value = static_cast<int64_t>(item->integerValue);
                if (item == &declaration)
                    break;
                ++value;
            }
        return owner + std::string(declaration.text) + " = " + std::to_string(value);
    }
    std::string type;
    if (!declaration.children.empty()) {
        const SyntaxNode &written = *declaration.children[0];
        type = " : " + slice(written, written.span.end);
    }
    return owner + std::string(declaration.text) + type;
}

std::string SignatureWriter::signature(const SyntaxNode &declaration) const {
    switch (declaration.kind) {
    case NodeKind::Function:
    case NodeKind::Method: {
        const SyntaxNode *body =
            declaration.children.size() > 2 ? declaration.children[2] : nullptr;
        bool hasBody = body != nullptr && body->kind != NodeKind::Missing;
        return slice(declaration, hasBody ? body->span.begin : declaration.span.end);
    }
    case NodeKind::Struct:
    case NodeKind::Class:
    case NodeKind::Interface:
    case NodeKind::Enum: {
        const frontend::SourceFile *file = checked_.sources().fileById(declaration.span.file);
        size_t brace = file->text().find('{', declaration.span.begin);
        return slice(declaration, std::min(brace, declaration.span.end));
    }
    case NodeKind::Parameter:
        return slice(declaration, declaration.span.end);
    case NodeKind::TypeParameter:
        return slice(declaration, declaration.span.end);
    case NodeKind::Field:
    case NodeKind::EnumMember:
        return member(declaration);
    default:
        return variable(declaration);
    }
}

std::string SignatureWriter::documentation(const SyntaxNode &declaration) const {
    const frontend::SourceFile *file = checked_.sources().fileById(declaration.span.file);
    if (file == nullptr)
        return {};
    std::string result;
    for (size_t line = file->lineColumn(declaration.span.begin).line; line > 1; --line) {
        std::string_view text = trimmed(file->lineText(line - 1));
        if (text.substr(0, 2) != "//")
            break;
        while (!text.empty() && text.front() == '/')
            text.remove_prefix(1);
        if (!text.empty() && text.front() == ' ')
            text.remove_prefix(1);
        result = std::string(text) + (result.empty() ? "" : "\n") + result;
    }
    return result;
}

} // namespace saqut::language
