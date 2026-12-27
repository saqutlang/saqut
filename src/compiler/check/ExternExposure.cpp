// ModuleDeclarer: what an `extern` block declares does not leave its file (DECISIONS.md K-164).
// The signature of an exported function or value and a public member of an exported class cannot
// write a handle or a struct of the block; a field of an exported struct can write a handle, so
// that it can be sent to a thread (K-166), but not a struct of the block.
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The first type of an `extern` block of `module` written anywhere in a type; null without one.
// `handles`: whether a handle counts.
const SyntaxNode *writtenLocal(const SyntaxNode &type, const ModuleScope &module, bool handles) {
    if (type.kind == NodeKind::NamedType) {
        auto found = module.structs.find(std::string(type.text));
        if (found != module.structs.end() && found->second->module == &module &&
            (found->second->layout != nullptr || (handles && found->second->externHandle)))
            return &type;
    }
    for (const SyntaxNode *child : type.children)
        if (child != nullptr)
            if (const SyntaxNode *inner = writtenLocal(*child, module, handles))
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
        else if (open && member->kind == NodeKind::Const) // `static const`
            for (const SyntaxNode *declarator : member->children)
                if (!declarator->children.empty())
                    types.push_back(declarator->children[0]);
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
        else if (item->kind == NodeKind::Struct)
            for (const SyntaxNode *field : item->children) {
                if (field->kind == NodeKind::Field && !field->children.empty())
                    types.push_back(field->children[0]);
            }
        else if (item->kind == NodeKind::Const || item->kind == NodeKind::Let)
            for (const SyntaxNode *declarator : item->children) {
                // a half-written `export const` has no type; mutation 1437: read anyway
                if (!declarator->children.empty() || compilerMutation() == 1437)
                    types.push_back(declarator->children[0]);
            }
        for (const SyntaxNode *type : types)
            // mutation 1083: a handle may be exported
            if (const SyntaxNode *local =
                    writtenLocal(*type, module, item->kind != NodeKind::Struct);
                local != nullptr && compilerMutation() != 1083) {
                bool handle = module.structs.at(std::string(local->text))->externHandle;
                report(DiagnosticCode::InvalidExport, *local,
                       "`" + std::string(local->text) + "` is a " +
                           (handle ? "handle" : "struct of an `extern` block") +
                           " of this file and cannot be used outside it",
                       "keep it `private` and offer a function or method that uses it");
                break;
            }
    }
}

} // namespace saqut::compiler
