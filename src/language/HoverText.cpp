// See HoverText.h.
#include "language/HoverText.h"

#include "language/TypeOutline.h"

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
                         writer.documentation(*block),
                         {}};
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
