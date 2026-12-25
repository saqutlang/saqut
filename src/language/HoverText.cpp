// See HoverText.h.
#include "language/HoverText.h"

#include "compiler/BuiltinMembers.h"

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

std::string method(std::string_view name, const compiler::MemberSignature &member) {
    if (!member.isMethod)
        return std::string(name) + " : " + compiler::tyName(member.result);
    std::string text = compiler::tyName(member.result) + " " + std::string(name) + "(";
    for (size_t i = 0; i < member.parameters.size(); ++i)
        text += (i == 0 ? "" : ", ") + compiler::tyName(member.parameters[i]);
    return text + ")";
}

// `a.length`, `int.max`, `Color.from`: no declaration in any file.
std::string builtinMember(const compiler::CheckedProgram &checked, const SyntaxNode &node) {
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
    if (base.is(TyKind::Enum) && name == "from")
        return "Result<" + compiler::tyName(base) + "> from(int)";
    if ((base.is(TyKind::Enum) || base.is(TyKind::Optional)) && name == "toString")
        return compiler::tyName(base) + ": string toString()";
    std::optional<compiler::MemberSignature> member = compiler::valueMember(base, name);
    if (!member)
        member = compiler::typeMember(base, name);
    if (!member && base.is(TyKind::Struct)) // `error.message`
        if (int field = base.structInfo()->fieldIndex(name); field >= 0)
            return name + " : " + compiler::tyName(base.structInfo()->fields[field].type);
    return member ? compiler::tyName(base) + ": " + method(name, *member) : std::string();
}

std::string builtin(const compiler::CheckedProgram &checked, const Occurrence &occurrence) {
    const SyntaxNode &node = *occurrence.node;
    if (node.kind == NodeKind::Member)
        return builtinMember(checked, node);
    if (node.text == "Error")
        return "Error Error(message : string, type : ErrorType, code : string)\n"
               "Error Error(message : string, cause : Error)";
    if (node.text == "ErrorType") {
        std::string members;
        for (const auto &member : checked.program().errorTypeEnum->members)
            members += (members.empty() ? "" : ", ") + member.name;
        return "enum ErrorType { " + members + " }";
    }
    if (node.text == "weak")
        return "weak<T> weak(object : T)";
    if (occurrence.call != nullptr) {
        auto target = checked.program().callTargets.find(occurrence.call);
        if (target != checked.program().callTargets.end() && target->second->builtin)
            return "void print(any value)";
    }
    return node.text == "print" ? "void print(any value)" : std::string();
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

std::string hoverSignature(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                           const Occurrence &occurrence) {
    // `handle.close()` and `block.load()` are written by nobody: their declaration says nothing
    auto member = checked.program().builtinMembers.find(occurrence.node);
    if (member != checked.program().builtinMembers.end()) {
        if (member->second == compiler::BuiltinMember::ForeignClose)
            return "void close()";
        if (member->second == compiler::BuiltinMember::ForeignLoad)
            return "Result<void> load()";
    }
    if (occurrence.declaration == nullptr)
        return builtin(checked, occurrence);
    const SyntaxNode *target =
        occurrence.definition != nullptr ? occurrence.definition : occurrence.declaration;
    std::string text = writer.signature(*target);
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
