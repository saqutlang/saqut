// ModuleDeclarer: a handle does not leave the file of its `extern` block (DECISIONS.md K-164).
// The signature of an exported function or value and a public member of an exported class cannot
// write it; a field of an exported struct can, so that it can be sent to a thread (K-166).
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The first `handle` type of `module` written anywhere in a type; null without one.
const SyntaxNode *writtenHandle(const SyntaxNode &type, const ModuleScope &module) {
    if (type.kind == NodeKind::NamedType) {
        auto found = module.structs.find(std::string(type.text));
        if (found != module.structs.end() && found->second->externHandle)
            return &type;
    }
    for (const SyntaxNode *child : type.children)
        if (child != nullptr)
            if (const SyntaxNode *inner = writtenHandle(*child, module))
                return inner;
    return nullptr;
}

// The type nodes of a function or method: its result and its parameters.
std::vector<const SyntaxNode *> signatureTypes(const SyntaxNode &function) {
    std::vector<const SyntaxNode *> types{function.children[0]};
    for (const SyntaxNode *parameter : function.children[1]->children)
        if (!parameter->children.empty())
            types.push_back(parameter->children[0]);
    return types;
}

void publicMemberTypes(const SyntaxNode &node, bool isPublic,
                       std::vector<const SyntaxNode *> &types) {
    for (const SyntaxNode *member : node.children) {
        if (member == nullptr)
            continue;
        bool open = isPublic || member->access == "public";
        if (member->kind == NodeKind::MemberGroup)
            publicMemberTypes(*member, open, types);
        else if (open && member->kind == NodeKind::Field && !member->children.empty())
            types.push_back(member->children[0]);
        else if (open && member->kind == NodeKind::Method)
            for (const SyntaxNode *type : signatureTypes(*member))
                types.push_back(type);
    }
}

} // namespace

void ModuleDeclarer::rejectExposedHandles(ModuleScope &module) {
    module_ = &module;
    for (const SyntaxNode *item : module.unit->children) {
        std::vector<const SyntaxNode *> types;
        if (!item->exported)
            continue;
        if (item->kind == NodeKind::Function)
            types = signatureTypes(*item);
        else if (item->kind == NodeKind::Class)
            publicMemberTypes(*item, false, types);
        else if (item->kind == NodeKind::Const || item->kind == NodeKind::Let)
            for (const SyntaxNode *declarator : item->children)
                types.push_back(declarator->children[0]);
        for (const SyntaxNode *type : types)
            // mutation 1083: a handle may be exported
            if (const SyntaxNode *handle = writtenHandle(*type, module);
                handle != nullptr && compilerMutation() != 1083) {
                report(DiagnosticCode::InvalidExport, *handle,
                       "`" + std::string(handle->text) +
                           "` is a handle of this file and cannot be used outside it",
                       "keep it `private` and offer a function or method that uses it");
                break;
            }
    }
}

} // namespace saqut::compiler
