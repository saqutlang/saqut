// See TypeOutline.h.
#include "language/TypeOutline.h"

#include "compiler/ProgramInfo.h"
#include "frontend/DeclarationText.h"
#include "support/CompilerMutation.h"

namespace saqut::language {

using frontend::NodeKind;
using frontend::SyntaxNode;

// `header { ... }` with one member on each line; `header {}` without any.
std::string outline(const std::string &header, const std::vector<std::string> &members) {
    std::string text = header + " {";
    for (const std::string &member : members)
        text += "\n    " + member;
    return text + (members.empty() ? "}" : "\n}");
}

namespace {

std::string written(const frontend::SourceFile &file, const SyntaxNode &node) {
    return frontend::oneLineSource(file, node.span.begin, node.span.end);
}

// `public string label<T>(a : T);` without body; a constructor has no return type.
std::string methodLine(const frontend::SourceFile &file, const SyntaxNode &method,
                       std::string_view access) {
    std::string text = access.empty() ? "" : std::string(access) + " ";
    if (!method.modifier.empty())
        text += std::string(method.modifier) + " ";
    const SyntaxNode *generics = nullptr, *parameters = nullptr, *body = nullptr;
    for (const SyntaxNode *child : method.children) {
        if (child->kind == NodeKind::TypeParameters)
            generics = child;
        else if (child->kind == NodeKind::ParameterList)
            parameters = child;
        else if (child->kind == NodeKind::Block)
            body = child;
    }
    if (!method.children.empty() && method.children[0]->kind != NodeKind::Missing &&
        method.children[0] != parameters)
        text += written(file, *method.children[0]) + " ";
    text += std::string(method.text);
    if (generics != nullptr && !generics->children.empty()) {
        std::string list;
        for (const SyntaxNode *parameter : generics->children)
            list += (list.empty() ? "" : ", ") + written(file, *parameter);
        text += "<" + list + ">";
    }
    std::string list;
    if (parameters != nullptr)
        for (const SyntaxNode *parameter : parameters->children)
            list += (list.empty() ? "" : ", ") +
                    (parameter->modifier.empty() || written(file, *parameter).starts_with("out ")
                         ? ""
                         : std::string(parameter->modifier) + " ") +
                    written(file, *parameter);
    text += "(" + list + ")";
    // mutation 1188: the body of a method is shown
    if (body != nullptr && compilerMutation() == 1188)
        text += " " + written(file, *body);
    return text + ";";
}

// The member lines of a struct, class or interface, in the order of the source. A class shows the
// access of each member (nothing written means private, but a constructor public); of a standard
// class only the public ones. A constructor keeps only what is written.
void memberLines(const frontend::SourceFile &file, const SyntaxNode &owner, bool hidePrivate,
                 std::string_view groupAccess, NodeKind kind, std::vector<std::string> &lines) {
    for (const SyntaxNode *member : owner.children) {
        if (member->kind == NodeKind::MemberGroup) {
            memberLines(file, *member, hidePrivate, member->access, kind, lines);
            continue;
        }
        if (kind == NodeKind::Class && member->kind == NodeKind::Const) { // `static const`
            std::string_view level = member->access.empty() ? groupAccess : member->access;
            if (hidePrivate && level != "public")
                continue;
            for (const SyntaxNode *declarator : member->children) {
                std::string line = std::string(level.empty() ? "private" : level) +
                                   " static const " + std::string(declarator->text);
                if (!declarator->children.empty() &&
                    declarator->children[0]->kind != NodeKind::Missing)
                    line += " : " + written(file, *declarator->children[0]);
                lines.push_back(line + ";");
            }
            continue;
        }
        bool field = member->kind == NodeKind::Field;
        if ((!field && member->kind != NodeKind::Method) || member->text.empty())
            continue;
        std::string_view access = member->access.empty() ? groupAccess : member->access;
        bool constructor =
            !field && (member->children.empty() || member->children[0]->kind == NodeKind::Missing ||
                       member->children[0]->kind == NodeKind::ParameterList);
        if (kind == NodeKind::Class) {
            bool open = access == "public" || (constructor && access.empty());
            // mutation 1189: the private members of a standard class are shown
            if (hidePrivate && !open && compilerMutation() != 1189)
                continue;
            if (access.empty() && !constructor)
                access = "private";
        }
        if (kind == NodeKind::Interface)
            access = {}; // every method of an interface is public and writes nothing
        if (!field) {
            lines.push_back(methodLine(file, *member, access));
            continue;
        }
        std::string line = access.empty() ? "" : std::string(access) + " ";
        line += std::string(member->text);
        if (!member->children.empty() && member->children[0]->kind != NodeKind::Missing)
            line += " : " + written(file, *member->children[0]);
        if (member->hasValue) // of a sized C struct
            line += " at " + std::to_string(member->integerValue);
        lines.push_back(line + ";");
    }
}

} // namespace

// What a hover on the name of a type shows: its members, never a body or a default value.
// Empty for a declaration that is not such a type.
std::string typeOutline(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                        const SyntaxNode &declaration, const OutlineOptions &options) {
    NodeKind kind = declaration.kind;
    if (kind != NodeKind::Enum && kind != NodeKind::Struct && kind != NodeKind::Class &&
        kind != NodeKind::Interface && kind != NodeKind::ExternBlock)
        return {};
    const frontend::SourceFile *file = checked.sources().fileById(declaration.span.file);
    if (file == nullptr)
        return {};
    bool isStandard = false;
    for (const auto &module : checked.sources().modules)
        isStandard =
            isStandard || (module.isStandard && module.file->id() == declaration.span.file);
    std::vector<std::string> lines;
    if (kind == NodeKind::Enum) {
        for (const SyntaxNode *member : declaration.children)
            if (member->kind == NodeKind::EnumMember && !member->text.empty())
                lines.push_back(written(*file, *member) + ",");
        if (compilerMutation() == 1187 && !lines.empty()) // mutation 1187: the last value is lost
            lines.pop_back();
    } else if (kind == NodeKind::ExternBlock) {
        for (const SyntaxNode *item : declaration.children)
            if (item->kind == NodeKind::Function)
                lines.push_back(writer.signature(*item) + ";");
        return outline(frontend::declarationHeader(*file, declaration), lines);
    } else {
        // a standard type is always seen from outside
        memberLines(*file, declaration, isStandard || options.outside, {}, kind, lines);
        if (options.limit != 0 && lines.size() > options.limit) {
            size_t left = lines.size() - options.limit;
            lines.resize(options.limit);
            lines.push_back("// " + std::to_string(left) + " more members");
        }
    }
    return outline(writer.signature(declaration), lines);
}

} // namespace saqut::language
