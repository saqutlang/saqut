// See HoverBody.h.
#include "language/HoverBody.h"

#include "compiler/ProgramInfo.h"
#include "language/TypeOutline.h"

#include <algorithm>

namespace saqut::language {

using compiler::Ty;
using compiler::TyKind;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr size_t kMemberLimit = 24;

// The struct or enum a value of `type` holds: through opt, Result, weak, arrays, channel, mutex.
Ty heldType(Ty type) {
    for (int depth = 0; depth < 32 && type != Ty::Error; ++depth) {
        type = type.unshared();
        if (type.is(TyKind::Optional) || type.is(TyKind::Result) || type.is(TyKind::Weak) ||
            type.is(TyKind::Array)) {
            type = type.element();
        } else if (compiler::isChannelTy(type) || compiler::isMutexTy(type)) {
            std::vector<Ty> arguments = type.parameters();
            if (arguments.empty())
                return Ty::Error;
            type = arguments[0];
        } else {
            return type;
        }
    }
    return Ty::Error;
}

// The type of a field or an enum value is that of the declaration that holds it.
Ty ownedType(const compiler::CheckedProgram &checked, const SyntaxNode &declaration) {
    for (const auto &module : checked.program().modules) {
        for (const auto &[name, info] : module->structs)
            for (const compiler::FieldInfo &field : info->fields)
                if (field.node == &declaration)
                    return field.type;
        for (const auto &[name, info] : module->enums)
            if (info->node != nullptr)
                for (const SyntaxNode *member : info->node->children)
                    if (member == &declaration)
                        return Ty::enumOf(info);
    }
    return Ty::Error;
}

// What a function or method declaration returns.
Ty returnedType(const compiler::CheckedProgram &checked, const SyntaxNode &declaration) {
    for (const auto &function : checked.program().functions)
        if (function->node == &declaration)
            return function->returnType;
    return Ty::Error;
}

// The type of the value the name stands for (of a function: what it returns); Ty::Error for a type
// or a module.
Ty valueType(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
             const Occurrence &occurrence) {
    const SyntaxNode *declaration = occurrence.declaration;
    auto written = [&]() {
        auto found = checked.program().types.find(occurrence.node);
        return found == checked.program().types.end() ? Ty::Error : found->second;
    };
    // `a.length`, `error.type`, `ErrorType.Other`
    if (declaration == nullptr)
        return occurrence.node->kind == NodeKind::Member ? written() : Ty::Error;
    switch (declaration->kind) {
    case NodeKind::Declarator:
    case NodeKind::Parameter:
    case NodeKind::ForEachStatement:
    case NodeKind::ForEachExpression:
    case NodeKind::ForEachValue:
    case NodeKind::Catch:
    case NodeKind::LockStatement:
        return writer.typeOf(*declaration);
    case NodeKind::Field:
        // the access says what a type parameter stands for
        if (occurrence.node->kind == NodeKind::Member && written() != Ty::Error)
            return written();
        return ownedType(checked, *declaration);
    case NodeKind::EnumMember:
        return ownedType(checked, *declaration);
    case NodeKind::Function:
    case NodeKind::Method:
        if (occurrence.call != nullptr) { // the call says what a type parameter stands for
            auto found = checked.program().types.find(occurrence.call);
            if (found != checked.program().types.end())
                return found->second;
        }
        return returnedType(checked, *declaration);
    default:
        return Ty::Error;
    }
}

bool holds(const SyntaxNode &node, const frontend::SourceFile &file, size_t offset) {
    return node.span.file == file.id() && offset >= node.span.begin && offset < node.span.end;
}

// The built-in `Error` and `ErrorType` are written in no file.
std::string builtinBody(Ty type) {
    std::vector<std::string> lines;
    if (type.is(TyKind::Enum)) {
        for (const compiler::EnumMember &member : type.enumInfo()->members)
            lines.push_back(member.name + ",");
        return outline("enum " + type.enumInfo()->name, lines);
    }
    for (const compiler::FieldInfo &field : type.structInfo()->fields)
        if (!isHiddenName(field.name))
            lines.push_back(field.name + " : " + compiler::tyName(field.type) + ";");
    return outline("struct " + type.structInfo()->name, lines);
}

std::string bodyOf(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                   const SyntaxNode &declaration, const frontend::SourceFile &file, size_t offset) {
    OutlineOptions options;
    options.outside = !holds(declaration, file, offset);
    options.limit = kMemberLimit;
    return typeOutline(checked, writer, declaration, options);
}

} // namespace

std::string hoverBody(const compiler::CheckedProgram &checked, const SignatureWriter &writer,
                      const Occurrence &occurrence, const frontend::SourceFile &file,
                      size_t offset) {
    // `new Box(3)`: the signature is the constructor's
    if (occurrence.definition != nullptr && occurrence.declaration != nullptr &&
        occurrence.declaration->kind == NodeKind::Class)
        return bodyOf(checked, writer, *occurrence.declaration, file, offset);
    Ty type = heldType(valueType(checked, writer, occurrence));
    if (type.is(TyKind::Enum)) {
        const SyntaxNode *node = type.enumInfo()->node;
        return node == nullptr ? builtinBody(type) : bodyOf(checked, writer, *node, file, offset);
    }
    if (!type.is(TyKind::Struct) || compiler::isHandleTy(type))
        return {};
    const compiler::StructInfo &info = *type.structInfo();
    if (info.externHandle)
        return {};
    if (info.node == nullptr)
        return info.module == nullptr ? builtinBody(type) : std::string();
    std::string text = bodyOf(checked, writer, *info.node, file, offset);
    for (const auto &[parameter, bound] : compiler::bindingsOf(type))
        if (!bound.is(TyKind::TypeParameter))
            text += "\n// " + parameter->name + " = " + compiler::tyName(bound);
    return text;
}

} // namespace saqut::language
