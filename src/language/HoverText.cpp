// See HoverText.h.
#include "language/HoverText.h"

#include "compiler/BuiltinMembers.h"
#include "frontend/DeclarationText.h"
#include "support/CompilerMutation.h"

#include <cctype>

namespace saqut::language {

using compiler::Ty;
using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

Ty typeOfNode(const compiler::CheckedProgram &checked, const SyntaxNode &node) {
    auto found = checked.program().types.find(&node);
    return found == checked.program().types.end() ? Ty::Error : found->second;
}

// One line for each way to call a method; a property is `name : type`.
std::string written(const std::string &prefix, const std::string &name,
                    const compiler::MemberSignature &member) {
    if (!member.isMethod)
        return prefix + name + " : " + compiler::tyName(member.result);
    std::string text;
    for (size_t count = member.requiredParameters; count <= member.parameters.size(); ++count)
        text += (text.empty() ? "" : "\n") + prefix + compiler::writtenMember(member, name, count);
    return text;
}

// `a.length`, `int.max`, `Color.from`: no declaration in any file.
std::string builtinMember(const compiler::CheckedProgram &checked, const SyntaxNode &node,
                          std::string &summary) {
    Ty base = typeOfNode(checked, *node.children[0]);
    std::string name(node.text);
    Ty own = typeOfNode(checked, node);
    if (own.is(TyKind::Enum) && own.enumInfo()->node == nullptr) // `ErrorType.NotFound`
        for (const auto &member : own.enumInfo()->members)
            if (member.name == name && node.children[0]->text == own.enumInfo()->name)
                return own.enumInfo()->name + "." + name + " = " + std::to_string(member.value);
    if (base.is(TyKind::Struct) && base.structInfo() == checked.program().errorStruct &&
        name == "stack")
        return "stack : string";
    if (base == Ty::Error)
        return {};
    if (base.is(TyKind::Enum) && name == "from") {
        compiler::MemberSignature from = compiler::enumFromMember(base);
        summary = from.summary;
        return written("", name, from);
    }
    std::optional<compiler::MemberSignature> member = compiler::valueMember(base, name);
    if ((base.is(TyKind::Enum) || base.is(TyKind::Optional)) && name == "toString")
        member = compiler::textMember();
    if (!member)
        member = compiler::typeMember(base, name);
    if (!member && base.is(TyKind::Struct)) // `error.message`
        if (int field = base.structInfo()->fieldIndex(name); field >= 0)
            return name + " : " + compiler::tyName(base.structInfo()->fields[field].type);
    if (!member)
        return {};
    summary = member->summary;
    return written(compiler::tyName(base) + ": ", name, *member);
}

// `header { ... }` with one member on each line; `header {}` without any.
std::string outline(const std::string &header, const std::vector<std::string> &members) {
    std::string text = header + " {";
    for (const std::string &member : members)
        text += "\n    " + member;
    return text + (members.empty() ? "}" : "\n}");
}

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
void memberLines(const frontend::SourceFile &file, const SyntaxNode &owner, bool isStandard,
                 std::string_view groupAccess, NodeKind kind, std::vector<std::string> &lines) {
    for (const SyntaxNode *member : owner.children) {
        if (member->kind == NodeKind::MemberGroup) {
            memberLines(file, *member, isStandard, member->access, kind, lines);
            continue;
        }
        if (kind == NodeKind::Class && member->kind == NodeKind::Const) { // `static const`
            std::string_view level = member->access.empty() ? groupAccess : member->access;
            if (isStandard && level != "public")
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
            if (isStandard && !open && compilerMutation() != 1189)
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

// What a hover on the name of a type shows: its members, never a body or a default value.
// Empty for a declaration that is not such a type.
std::string typeOutline(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                        const SyntaxNode &declaration) {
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
        memberLines(*file, declaration, isStandard, {}, kind, lines);
    }
    return outline(writer.signature(declaration), lines);
}

std::string builtin(const compiler::CheckedProgram &checked, const Occurrence &occurrence,
                    std::string &summary) {
    const SyntaxNode &node = *occurrence.node;
    if (node.kind == NodeKind::Member)
        return builtinMember(checked, node, summary);
    if (node.text == "Error")
        return "Error Error(message : string, type : ErrorType, code : string)\n"
               "Error Error(message : string, cause : Error)";
    if (node.text == "ErrorType") {
        std::vector<std::string> members;
        for (const auto &member : checked.program().errorTypeEnum->members)
            members.push_back(member.name + ",");
        return outline("enum ErrorType", members);
    }
    if (node.text == "weak")
        return "weak<T> weak(object : T)";
    if (occurrence.call != nullptr) {
        auto target = checked.program().callTargets.find(occurrence.call);
        if (target != checked.program().callTargets.end() && target->second->builtin)
            return "void print(value : any)";
    }
    return node.text == "print" ? "void print(value : any)" : std::string();
}

// `// T = int` lines of a call of a generic function.
std::string callBindings(const compiler::CheckedProgram &checked, const SyntaxNode &call) {
    const compiler::TypedProgram &program = checked.program();
    auto arguments = program.typeArguments.find(&call);
    auto target = program.callTargets.find(&call);
    if (arguments == program.typeArguments.end() || target == program.callTargets.end())
        return {};
    std::string text;
    const auto &parameters = target->second->typeParameters;
    for (size_t i = 0; i < parameters.size() && i < arguments->second.size(); ++i)
        text += "\n// " + parameters[i]->name + " = " + compiler::tyName(arguments->second[i]);
    return text;
}

// The same for a member of a generic struct or class: the bindings of the object's type.
std::string objectBindings(const compiler::CheckedProgram &checked, const SyntaxNode &node) {
    Ty base = typeOfNode(checked, *node.children[0]);
    if (!base.is(TyKind::Struct))
        return {};
    std::string text;
    for (const auto &[parameter, type] : compiler::bindingsOf(base))
        if (!type.is(TyKind::TypeParameter))
            text += "\n// " + parameter->name + " = " + compiler::tyName(type);
    return text;
}

} // namespace

std::optional<Hover> externBlockHover(const compiler::CheckedProgram &checked,
                                      const SignatureWriter &writer,
                                      const frontend::SourceFile &file, size_t offset) {
    std::string_view text = file.text();
    auto part = [&](size_t i) {
        return i < text.size() && (std::isalnum(static_cast<unsigned char>(text[i])) ||
                                   text[i] == '_' || static_cast<unsigned char>(text[i]) >= 0x80);
    };
    if (!part(offset))
        return std::nullopt;
    size_t begin = offset, end = offset;
    while (begin > 0 && part(begin - 1))
        --begin;
    while (part(end))
        ++end;
    std::string_view word = text.substr(begin, end - begin);
    for (const auto &module : checked.sources().modules) {
        if (module.file->id() != file.id())
            continue;
        for (const SyntaxNode *block : module.unit->children) {
            if (block->kind != NodeKind::ExternBlock || block->text != word)
                continue;
            // its name after `as`, or `name.load`
            bool named = block->text.data() == word.data();
            if (!named && !text.substr(end).starts_with(".load"))
                continue;
            return Hover{{file.id(), begin, end},
                         typeOutline(checked, writer, *block),
                         writer.documentation(*block)};
        }
    }
    return std::nullopt;
}

std::string hoverSignature(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                           const Occurrence &occurrence, std::string &summary) {
    // `handle.close()` and `block.load()` are written by nobody: their declaration says nothing
    auto member = checked.program().builtinMembers.find(occurrence.node);
    if (member != checked.program().builtinMembers.end()) {
        if (member->second == compiler::BuiltinMember::ForeignClose) {
            summary = compiler::foreignCloseMember().summary;
            return written("", "close", compiler::foreignCloseMember());
        }
        if (member->second == compiler::BuiltinMember::ForeignLoad) {
            summary = compiler::foreignLoadMember().summary;
            return written("", "load", compiler::foreignLoadMember());
        }
    }
    if (occurrence.declaration == nullptr)
        return builtin(checked, occurrence, summary);
    const SyntaxNode *target =
        occurrence.definition != nullptr ? occurrence.definition : occurrence.declaration;
    std::string text = typeOutline(checked, writer, *target);
    if (text.empty())
        text = writer.signature(*target);
    const SyntaxNode &node = *occurrence.node;
    if (occurrence.call != nullptr)
        text += callBindings(checked, *occurrence.call);
    if (node.kind == NodeKind::Member)
        text += objectBindings(checked, node);
    if (node.kind == NodeKind::NamedType && !node.children.empty()) {
        const frontend::SourceFile *file = checked.sources().fileById(node.span.file);
        text +=
            "\n// here: " + std::string(file->text().substr(node.span.begin, node.span.length()));
    }
    return text;
}

} // namespace saqut::language
